;; __sdcc_call_hl — indirect call helper for function-pointer calls.
;;
;; Entry:
;;   HL = callee address
;;   [SP] = return address back to the caller after `call __sdcc_call_hl`
;;
;; Sequence:
;;   jp (hl)       ; the helper was itself reached via `call`, so the
;;                 ; caller continuation is already on the stack

	.module rt_sdcc_call_hl
	.optsdcc -mz80

	.globl ___sdcc_call_hl

	.area _CODE
___sdcc_call_hl::
	jp (hl)
