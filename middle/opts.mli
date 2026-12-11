type opt_type = TailCall

type opt_state =
  | OptEnabled
  | OptLocallyDisabled (** for code regions, where opt is not allowed *)
  | OptGloballyDisabled
  (** when user doesn't pass "enable some optimization" to the compiler (e.g. -O2) *)

(** Settings of compilation, which represent enabled or disabled some optimization. *)
val opts : (opt_type, opt_state) Hashtbl.t

(** Check whether optimization is permitted now or not. *)
val is_permitted : opt_type -> bool

(** Set optimizations' config *)
val init_opts : ?configured_opts:(opt_type * opt_state) list -> unit -> unit

(** For disable optimization in local regions where that's not allowed *)
val disable_locally : opt_type -> (unit -> 'a) -> 'a
