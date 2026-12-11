open Printf

type reg =
  | ROffset of reg * int (** e.g. -32[rsp] *)
  | ROffset2 of reg * int * int (** e.g. -32[rsp] + 8 *)
  | Temp_reg of int
  | RU of string

(* type reg_or_mem =  *)
(* | Reg of reg *)
(* | Mem of  *)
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
  | ROffset2 (r, n1, n2) -> fprintf ppf "%d[%a] %a" n1 pp_reg r pp_num n2
;;

type instr =
  | Push of reg (* but this can store and in memory *)
  | Pop of reg
  | Jmp of string
  | Je of string
  | Jne of string
  | Jg of string
  | Jge of string
  | Jl of string
  | Jle of string
  | Label of string
  | Comment of string
  | Ret

(*
   | Addi of reg * reg * int
  | Add of reg * reg * reg
  | Sub of reg * reg * reg
  | Mul of reg * reg * reg
  | Div of reg * reg * reg
  | Mulw of reg * reg * reg (** RV64M *)
  | And_ of reg * reg * reg (** AND. and rd, rs1, rs2. ▸rd = rs1 & rs2 *)
  | Or_ of reg * reg * reg
  | Slt of reg * reg * reg (** Set Less Than.  slt rd, rs1, rs2.  rd = (rs1 < rs2) *)
  | Slti of reg * reg * int
  | Sltiu of reg * reg * int
  (** Set Less Than Immediate Unsigned.  sltiu rd,rs1,imm.  x[rd] = x[rs1] <u sext(immediate) *)
  | Li of reg * int
  | Ecall
  | J of string (** A near non-returnable jump *)
  | Jal of string (** A near returnable jump *)
  | Tail of string (** A far non-returnable jump *)
  | Call of string (** A far returnable jump *)
  | Jalr of reg * reg (** Jump to address in 2st reg with offset and save ra in 1st reg *)
  | Lla of reg * string
  | Lw of reg * reg
  | Ld of reg * reg (** [ld ra, (sp)] *)
  | Sw of reg * reg
  | Sd of reg * reg
  | Mv of reg * reg
  | Beq of reg * reg * string
  | Bne of reg * reg * string
  | Blt of reg * reg * string
  | Ble of reg * reg * string *)

let amount_args_in_regs = 5 (* First 5 args in registers and other on heap *)
let amount_args_to_save = amount_args_in_regs + 1
let is_arg_in_reg index = index < amount_args_to_save

(** Arguments passing registers *)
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

(* let code : (instr * string) Queue.t = Queue.create () *)

(* let rec flush_queue ppf =
  if Queue.is_empty code
  then ()
  else
    let open Format in
    let i, comm = Queue.pop code in
    (match i with
     | Comment "" -> ()
     | Comment s -> fprintf ppf "# %s\n%!" s
     | Label _ ->
       fprintf ppf "%a" pp_instr i;
       if comm <> "" then fprintf ppf " # %s" comm;
       fprintf ppf "\n"
     | _ ->
       fprintf ppf "  %a" pp_instr i;
       if comm <> "" then fprintf ppf " # %s" comm;
       fprintf ppf "\n");
    flush_queue ppf
;;

let emit ?(comm = "") instr = instr (fun i -> Queue.add (i, comm) code) *)
