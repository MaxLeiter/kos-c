target datalayout = "e-m:e-p:16:8-i8:8-i16:8-i32:8-i64:8-f32:8-f64:8-a:8-n8:16-S8"
target triple = "z80-none-none"

define i16 @local(i16 %v) {
  %p = alloca i16
  store i16 %v, ptr %p
  %r = load i16, ptr %p
  ret i16 %r
}
