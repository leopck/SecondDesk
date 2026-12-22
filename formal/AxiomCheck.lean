import Lean.Elab.Command
import Lean.Util.CollectAxioms
import SecondDesk

/-!
  Axiom verification suite for all SecondDesk formal theorems.
  1. Programmatically verifies at elaboration time that every theorem depends ONLY on
     standard Lean axioms (`propext`, `Quot.sound`, `Classical.choice`) and NEVER `sorryAx`
     or any custom axiom.
  2. Emits `#print axioms` for every key theorem so the exact dependency set is auditable.
-/

open Lean Elab Command

private def allowedAxioms : List Name :=
  [``propext, ``Quot.sound, ``Classical.choice]

private def keyTheorems : List Name :=
  [ ``SecondDesk.ClipboardProtocol.filterForPeer_rc3_compat
  , ``SecondDesk.ClipboardProtocol.filterForPeer_rc3_compat_le_seven
  , ``SecondDesk.ClipboardProtocol.parseSkipUnknown_preserves_known
  , ``SecondDesk.ClipboardProtocol.no_echo_after_remote_apply
  , ``SecondDesk.ClipboardProtocol.local_change_after_remote_captures
  , ``SecondDesk.ClipboardProtocol.acl_off_blocks_all
  , ``SecondDesk.ClipboardProtocol.acl_readonly_blocks_client_write
  , ``SecondDesk.ClipboardProtocol.acl_readonly_allows_host_read
  , ``SecondDesk.ClipboardProtocol.pump_preserves_flight_bound
  , ``SecondDesk.ClipboardProtocol.pump_strictly_advances_or_blocks
  , ``SecondDesk.VideoControl.init_in_bounds
  , ``SecondDesk.VideoControl.zero_loss_preserves_target
  , ``SecondDesk.VideoControl.aimd_step_preserves_bounds
  , ``SecondDesk.VideoControl.aimd_trace_preserves_bounds
  , ``SecondDesk.VideoControl.refinement_count_le_two
  , ``SecondDesk.VideoControl.refinement_stops_after_two
  , ``SecondDesk.VideoControl.motion_resets_refinement
  , ``SecondDesk.MouseProtocol.drag_move_always_reliable
  , ``SecondDesk.MouseProtocol.click_flushes_exact_reliable_coords_first
  , ``SecondDesk.MouseProtocol.settle_clears_pending_and_emits_exact_coords
  , ``SecondDesk.MouseProtocol.settle_idempotent_when_clean
  , ``SecondDesk.MstscExtensions.normalizePath_no_parent_escape
  , ``SecondDesk.MstscExtensions.normalizePath_root_escape_none
  , ``SecondDesk.MstscExtensions.backoff_bounded
  , ``SecondDesk.MstscExtensions.user_cancel_terminates
  , ``SecondDesk.MstscExtensions.teardown_always_restores
  , ``SecondDesk.MstscExtensions.teardown_trace_always_restores
  ]

#eval show CommandElabM Unit from do
  for thm in keyTheorems do
    let axioms ← collectAxioms thm
    for ax in axioms do
      if ax == ``sorryAx then
        throwError "Theorem {thm} depends on sorryAx!"
      if !allowedAxioms.contains ax then
        throwError "Theorem {thm} depends on disallowed axiom {ax}!"

#print axioms SecondDesk.ClipboardProtocol.filterForPeer_rc3_compat
#print axioms SecondDesk.ClipboardProtocol.filterForPeer_rc3_compat_le_seven
#print axioms SecondDesk.ClipboardProtocol.parseSkipUnknown_preserves_known
#print axioms SecondDesk.ClipboardProtocol.no_echo_after_remote_apply
#print axioms SecondDesk.ClipboardProtocol.local_change_after_remote_captures
#print axioms SecondDesk.ClipboardProtocol.acl_off_blocks_all
#print axioms SecondDesk.ClipboardProtocol.acl_readonly_blocks_client_write
#print axioms SecondDesk.ClipboardProtocol.acl_readonly_allows_host_read
#print axioms SecondDesk.ClipboardProtocol.pump_preserves_flight_bound
#print axioms SecondDesk.ClipboardProtocol.pump_strictly_advances_or_blocks
#print axioms SecondDesk.VideoControl.init_in_bounds
#print axioms SecondDesk.VideoControl.zero_loss_preserves_target
#print axioms SecondDesk.VideoControl.aimd_step_preserves_bounds
#print axioms SecondDesk.VideoControl.aimd_trace_preserves_bounds
#print axioms SecondDesk.VideoControl.refinement_count_le_two
#print axioms SecondDesk.VideoControl.refinement_stops_after_two
#print axioms SecondDesk.VideoControl.motion_resets_refinement
#print axioms SecondDesk.MouseProtocol.drag_move_always_reliable
#print axioms SecondDesk.MouseProtocol.click_flushes_exact_reliable_coords_first
#print axioms SecondDesk.MouseProtocol.settle_clears_pending_and_emits_exact_coords
#print axioms SecondDesk.MouseProtocol.settle_idempotent_when_clean
#print axioms SecondDesk.MstscExtensions.normalizePath_no_parent_escape
#print axioms SecondDesk.MstscExtensions.normalizePath_root_escape_none
#print axioms SecondDesk.MstscExtensions.backoff_bounded
#print axioms SecondDesk.MstscExtensions.user_cancel_terminates
#print axioms SecondDesk.MstscExtensions.teardown_always_restores
#print axioms SecondDesk.MstscExtensions.teardown_trace_always_restores
