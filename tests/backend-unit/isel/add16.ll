; M1 gate: i16 add. Must produce `add hl, de` (or equivalent add+reg16).
;
; Data layout matches docs/abi.md §"Triple and data layout".
target datalayout = "e-m:e-p:16:8-i8:8-i16:8-i32:8-i64:8-f32:8-f64:8-a:8-n8:16-S8"
target triple = "z80-none-none"

define i16 @add(i16 %a, i16 %b) {
  %r = add i16 %a, %b
  ret i16 %r
}
