/**
 * @file Hjson grammar for tree-sitter, derived from tree-sitter-json and tree-sitter-jsonc
 * @license MIT
 * @see {@link https://hjson.github.io/syntax.html|Hjson syntax}
 */

module.exports = grammar({
  name: "hjson",

  // In the order of the scanner's TokenType.
  externals: ($) => [$.unquoted_key, $.number, $.true, $.false, $.null, $.quoteless_string, $._error_sentinel],

  extras: ($) => [/\s/, $.comment],

  rules: {
    // The braces of the root object may be left out.
    document: ($) => optional(choice($._value, alias($._braceless_object, $.object))),

    _value: ($) => choice($.object, $.array, $.number, $.string, $.true, $.false, $.null),

    object: ($) => seq("{", repeat(seq($.pair, optional(","))), "}"),

    _braceless_object: ($) => repeat1(seq($.pair, optional(","))),

    pair: ($) =>
      seq(field("key", choice(alias($._quoted_key, $.string), $.unquoted_key)), ":", field("value", $._value)),

    _quoted_key: ($) => $.quoted_string,

    array: ($) => seq("[", repeat(seq($._value, optional(","))), "]"),

    string: ($) => choice($.quoted_string, $.multiline_string, $.quoteless_string),

    quoted_string: ($) => choice(quoted($, '"', /[^\\"\n]+/), quoted($, "'", /[^\\'\n]+/)),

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
