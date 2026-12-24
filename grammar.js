/**
 * @file Hjson grammar for tree-sitter, derived from tree-sitter-json and tree-sitter-jsonc
 * @license MIT
 * @see {@link https://hjson.github.io/syntax.html|Hjson syntax}
 */

const decimalDigits = /\d+/;

module.exports = grammar({
  name: "hjson",

  extras: ($) => [/\s/, $.comment],

  rules: {
    document: ($) => optional($._value),

    _value: ($) => choice($.object, $.array, $.number, $.string, $.true, $.false, $.null),

    object: ($) => seq("{", separated($.pair), "}"),

    pair: ($) => seq(field("key", choice($.string, $.number)), ":", field("value", $._value)),

    array: ($) => seq("[", separated($._value), "]"),

    string: ($) => choice($.quoted_string, $.multiline_string),

    quoted_string: ($) => choice(quoted($, '"', /[^\\"\n]+/), quoted($, "'", /[^\\'\n]+/)),

    // Ends at the first run of three single quotes; everything before it is literal.
    multiline_string: (_) => token(seq("'''", repeat(choice(/[^']/, /'[^']/, /''[^']/)), "'''")),

    escape_sequence: (_) => token.immediate(seq("\\", /["'\\/bfnrtu]/)),

    number: (_) => {
      const sign = optional(choice("-", "+"));
      const integer = seq(sign, choice("0", seq(/[1-9]/, optional(decimalDigits))));
      const exponent = seq(choice("e", "E"), sign, decimalDigits);

      return token(
        choice(
          seq(choice("0x", "0X"), /[\da-fA-F]+/),
          seq(integer, ".", optional(decimalDigits), optional(exponent)),
          seq(".", decimalDigits, optional(exponent)),
          seq(integer, optional(exponent)),
          seq(choice("0b", "0B"), /[0-1]+/),
          seq(choice("0o", "0O"), /[0-7]+/),
        ),
      );
    },

    true: (_) => "true",

    false: (_) => "false",

    null: (_) => "null",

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
 * Zero or more values, each pair separated by a comma or a line break, with an
 * optional trailing separator.
 *
 * @param {RuleOrLiteral} rule
 */
function separated(rule) {
  return optional(seq(rule, repeat(seq(/,|\n/, optional(rule)))));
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
  return seq(quote, repeat(choice(token.immediate(prec(1, content)), $.escape_sequence)), quote);
}
