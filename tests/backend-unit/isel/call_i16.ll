target datalayout = "e-m:e-p:16:8-i8:8-i16:8-i32:8-i64:8-f32:8-f64:8-a:8-n8:16-S8"
target triple = "z80-none-none"

declare i16 @callee(i16)

define i16 @caller(i16 %x) {
  %r = call i16 @callee(i16 %x)
  ret i16 %r
}
