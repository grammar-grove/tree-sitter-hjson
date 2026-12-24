/**
 * @file Hjson grammar for tree-sitter, derived from tree-sitter-json and tree-sitter-jsonc
 * @license MIT
 * @see {@link https://hjson.github.io/syntax.html|Hjson syntax}
 */

module.exports = grammar({
  name: "hjson",

  // In the order of the scanner's TokenType.
  externals: ($) => [
    $.unquoted_key,
    $.number,
    $.true,
    $.false,
    $.null,
    $.quoteless_string,
    // Empty tokens that classify a document starting with a bare word.
    $._root_value,
    $._root_key,
    // The missing value of the last member of an object without braces.
    $._empty_value,
    $._error_sentinel,
  ],

  extras: ($) => [/\s/, $.comment],

  rules: {
    // The braces of the root object may be left out.
    document: ($) =>
      optional(
        choice(
          seq(optional($._root_value), $._value),
          seq(optional($._root_key), alias($._braceless_object, $.object)),
        ),
      ),

    _value: ($) => choice($.object, $.array, $.number, $.string, $.true, $.false, $.null),

    object: ($) => seq("{", repeat(seq($.pair, optional(","))), "}"),

    _braceless_object: ($) => repeat1(seq(alias($._braceless_pair, $.pair), optional(","))),

    _braceless_pair: ($) => member($, choice($._value, alias($._empty_string, $.string))),

    _empty_string: ($) => alias($._empty_value, $.quoteless_string),

    pair: ($) => member($, $._value),

    _quoted_key: ($) => $.quoted_string,

    array: ($) => seq("[", repeat(seq($._value, optional(","))), "]"),

    string: ($) => choice($.quoted_string, $.multiline_string, $.quoteless_string),

    quoted_string: ($) => choice(quoted($, '"', /[^\\"\r\n]+/), quoted($, "'", /[^\\'\r\n]+/)),

    // Ends at the first run of three single quotes; everything before it is literal.
    multiline_string: (_) => token(seq("'''", repeat(choice(/[^']/, /'[^']/, /''[^']/)), "'''")),

    escape_sequence: (_) => token.immediate(seq("\\", choice(/["'\\/bfnrt]/, /u[0-9a-fA-F]{4}/))),

    comment: (_) =>
      token(
        choice(
          seq("#", /.*/),
          seq("//", /.*/),
          // A block comment ends at the first "*/": each run of stars inside it
          // is followed by something other than a star or a slash.
          seq("/*", repeat(choice(/[^*]/, /\*+[^*/]/)), /\*+\//),
        ),
      ),
  },
});

/**
 * A key, a colon and a value.
 *
 * @param {GrammarSymbols<string>} $
 * @param {RuleOrLiteral} value
 */
function member($, value) {
  return seq(field("key", choice(alias($._quoted_key, $.string), $.unquoted_key)), ":", field("value", value));
}

/**
 * A string between two quotes of the same kind. Content outranks comments so
 * that "#" and "//" stay part of the string.
 *
 * @param {GrammarSymbols<string>} $
 * @param {string} quote
 * @param {RegExp} content
 */
function quoted($, quote, content) {
  return seq(quote, repeat(choice(token.immediate(prec(1, content)), $.escape_sequence)), token.immediate(quote));
}
