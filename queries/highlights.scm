(string) @string

(pair
  key: (_) @keyword)

(object
  "{" @escape
  (_)
  "}" @escape)

(number) @number

[
  (true)
  (false)
  (null)
] @constant.builtin

(comment) @comment
