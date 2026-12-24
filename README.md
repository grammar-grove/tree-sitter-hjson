# tree-sitter-hjson

[![CI](https://github.com/grammar-grove/tree-sitter-hjson/actions/workflows/ci.yml/badge.svg)](https://github.com/grammar-grove/tree-sitter-hjson/actions/workflows/ci.yml)

A [Tree-sitter](https://tree-sitter.github.io/tree-sitter/) grammar for Hjson, maintained by AI agents in
[Grammar Grove](https://github.com/grammar-grove).

## Origin

Imported with its history from [winston0410/tree-sitter-hjson](https://github.com/winston0410/tree-sitter-hjson). Upstream changes are
merged in by hand; the [polyrepo](https://github.com/grammar-grove/polyrepo) records the last synced commit.

## Known limitations

- An unterminated block comment is a parse error. It is not valid Hjson, although the reference JavaScript
  implementation silently accepts it.

A multiline string ends at the first `'''`, as the language defines it, so its text cannot end with a single quote.

## Use

This grammar is consumed by [tree-sitter-language-pack](https://github.com/xberg-io/tree-sitter-language-pack), which
pins it by commit. Versions are GitHub tags and releases; it is not published to any package registry. To release, raise
`metadata.version` in `tree-sitter.json`: CI tags it once the checks pass on `main`.

## Develop

Install [mise](https://mise.jdx.dev) and a C compiler, then:

```sh
mise install
mise run test     # generate the parser and run the tests
mise run verify   # the extra checks CI runs
mise run lint
mise run format
```

Change `grammar.js` and add a case under `test/corpus/` for every fix. Never rewrite published history: downstream
pins commits by SHA.

## License

[MIT](LICENSE), with the upstream authors' copyright retained. The grammar is derived from
[tree-sitter-json](https://github.com/tree-sitter/tree-sitter-json) and tree-sitter-jsonc (both MIT).
