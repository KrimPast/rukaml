type reg =
  | ROffset of reg * int
  | Temp_reg of int
  | RU of string

let pp_num ppf n =
  let open Format in
  if n > 0 then fprintf ppf "+%d" n else fprintf ppf "%d" n
;;

let rec pp_reg ppf =
  let open Format in
  function
  | RU s -> fprintf ppf "%s" s
  | Temp_reg n -> fprintf ppf "t%d" n
  | ROffset (r, 0) -> fprintf ppf "[%a]" pp_reg r
  | ROffset (r, n) -> fprintf ppf "[%a%a]" pp_reg r pp_num n
;;

let amount_args_in_regs = 5 (* first 5 args in registers and other on heap *)
let amount_args_to_save = amount_args_in_regs + 1
let is_arg_in_reg index = index < amount_args_to_save

(** System-V ABI, arguments passing registers *)
(*
   Arguments:     rdi, rsi, rdx, rcx, r8, r9 (then stack)
   Return:        rax (and rdx for 128-bit)
   Caller-saved:  rax, rcx, rdx, rsi, rdi, r8-r11
   Callee-saved:  rbx, rbp, r12-r15
   Stack:         16-byte aligned before call
*)

(** used to pass 1st argument to functions *)
let rdi = RU "rdi"

(** used to pass 2nd argument to functions *)
let rsi = RU "rsi"

(** used to pass 3rd argument to functions / 2nd return register *)
let rdx = RU "rdx"

(** used to pass 4th argument to functions *)
let rcx = RU "rcx"

(** used to pass 5th argument to functions *)
let r8 = RU "r8"

(** used to pass 6th argument to functions *)
let r9 = RU "r9"

(** 1st return register *)
let rax = RU "rax"

let rsp = RU "rsp"
let rbp = RU "rbp"
let al = RU "al"
let r11 = RU "r11"
let r12 = RU "r12"
let r13 = RU "r13"
let r14 = RU "r14"
let regs_to_save = [ rdi; rsi; rdx; rcx; r8 ]

let get_regs_to_save argc =
  List.take argc regs_to_save @ if argc > amount_args_in_regs then [ r9 ] else []
;;
