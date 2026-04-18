target datalayout = "e-m:e-p:16:8-i8:8-i16:8-i32:8-i64:8-f32:8-f64:8-a:8-n8:16-S8"
target triple = "z80-none-none"

@g = global i16 0, align 1

define void @copy(i16 %v) {
  store i16 %v, ptr @g
  ret void
}

define i16 @read() {
  %v = load i16, ptr @g
  ret i16 %v
}
