open ANF
open Frontend

type opt_type = TailCall

type opt_state =
  | OptEnabled
  | OptLocallyDisabled (* for code regions, where opt is not allowed *)
  | OptGloballyDisabled
(* when user not passed "enable some optimization" to the compiler (e.g. -O2) *)

let opts : (opt_type, opt_state) Hashtbl.t = Hashtbl.create 5
let is_permitted opt = Hashtbl.find opts opt = OptEnabled

let init_opts ?(configured_opts = []) () =
  Hashtbl.add opts TailCall OptEnabled;
  List.iter (fun (k, v) -> Hashtbl.replace opts k v) configured_opts
;;

let disable_locally opt (f : unit -> 'a) : 'a =
  let state = Hashtbl.find opts opt in
  assert (state <> OptLocallyDisabled);
  if state = OptEnabled
  then (
    Hashtbl.replace opts opt OptLocallyDisabled;
    let res = f () in
    Hashtbl.replace opts opt OptEnabled;
    res)
  else f ()
;;
