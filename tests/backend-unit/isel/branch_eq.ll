target datalayout = "e-m:e-p:16:8-i8:8-i16:8-i32:8-i64:8-f32:8-f64:8-a:8-n8:16-S8"
target triple = "z80-none-none"

define i16 @cmp_eq(i8 %a, i8 %b) {
  %c = icmp eq i8 %a, %b
  br i1 %c, label %eq, label %ne
eq:
  ret i16 1
ne:
  ret i16 0
}
