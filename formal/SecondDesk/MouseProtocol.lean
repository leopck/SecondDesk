namespace SecondDesk.MouseProtocol

/-- Control stream channel identifier for mouse packets (`CTRL_CHANNEL_MOUSE` in `InputStream.c`). -/
def CTRL_CHANNEL_MOUSE : Nat := 1

/-- ENet packet delivery mode. -/
inductive DeliveryMode where
  | reliable
  | unreliableSequenced
deriving DecidableEq, Repr

/-- Absolute mouse coordinates and reference surface dimensions. -/
structure AbsCoords where
  x : Int
  y : Int
  refW : Nat
  refH : Nat
deriving DecidableEq, Repr

/-- Mouse packet payload kinds emitted on `CTRL_CHANNEL_MOUSE`. -/
inductive MousePayload where
  | absMove (coords : AbsCoords)
  | relMove (dx dy : Int)
  | buttonPress (button : Nat)
  | buttonRelease (button : Nat)
deriving DecidableEq, Repr

/-- Packet queued on the input control stream. -/
structure MousePacket where
  channel : Nat := CTRL_CHANNEL_MOUSE
  delivery : DeliveryMode
  payload : MousePayload
deriving DecidableEq, Repr

/-- State machine matching `InputStream.c` hover/drag/click/settle tracking:
    - `buttonsHeld`: bitmask of currently depressed mouse buttons (`0` = hover, `≠ 0` = drag)
    - `pendingSettle`: true when the last absolute position was sent unreliable (`lastAbsSentUnreliable`)
    - `lastAbs`: most recent absolute coordinates sent to the host -/
structure MouseState where
  buttonsHeld : Nat := 0
  pendingSettle : Bool := false
  lastAbs : AbsCoords := { x := 0, y := 0, refW := 0, refH := 0 }
deriving DecidableEq, Repr

/-- Send an absolute mouse position update (`sendMousePositionLocked`).
    Hover moves (`buttonsHeld = 0`) use unreliable sequenced delivery and arm `pendingSettle`;
    drag moves (`buttonsHeld ≠ 0`) use reliable delivery and clear `pendingSettle`. -/
def sendAbsMove (st : MouseState) (coords : AbsCoords) : MouseState × List MousePacket :=
  if st.buttonsHeld ≠ 0 then
    let pkt : MousePacket :=
      { channel := CTRL_CHANNEL_MOUSE
        delivery := .reliable
        payload := .absMove coords }
    ({ st with lastAbs := coords, pendingSettle := false }, [pkt])
  else
    let pkt : MousePacket :=
      { channel := CTRL_CHANNEL_MOUSE
        delivery := .unreliableSequenced
        payload := .absMove coords }
    ({ st with lastAbs := coords, pendingSettle := true }, [pkt])

/-- Flush the last absolute coordinates reliably if an unreliable hover is pending
    (`ensureReliableMousePositionLocked`). -/
def flushReliablePosition (st : MouseState) : MouseState × List MousePacket :=
  if st.pendingSettle then
    let pkt : MousePacket :=
      { channel := CTRL_CHANNEL_MOUSE
        delivery := .reliable
        payload := .absMove st.lastAbs }
    ({ st with pendingSettle := false }, [pkt])
  else
    (st, [])

/-- Send a mouse button press (`LiSendMouseButtonEvent` with `BUTTON_ACTION_PRESS`):
    flushes any pending unreliable hover position reliably BEFORE queuing the button press,
    then sets the button's bit in `buttonsHeld`. -/
def sendButtonPress (st : MouseState) (button : Nat) : MouseState × List MousePacket :=
  let (st1, flushPkts) := flushReliablePosition st
  let btnPkt : MousePacket :=
    { channel := CTRL_CHANNEL_MOUSE
      delivery := .reliable
      payload := .buttonPress button }
  let st2 : MouseState := { st1 with buttonsHeld := st1.buttonsHeld ||| (1 <<< button) }
  (st2, flushPkts ++ [btnPkt])

/-- Send a mouse button release (`LiSendMouseButtonEvent` with `BUTTON_ACTION_RELEASE`). -/
def sendButtonRelease (st : MouseState) (button : Nat) : MouseState × List MousePacket :=
  let btnPkt : MousePacket :=
    { channel := CTRL_CHANNEL_MOUSE
      delivery := .reliable
      payload := .buttonRelease button }
  let mask := 1 <<< button
  let st1 : MouseState := { st with buttonsHeld := st.buttonsHeld &&& (st.buttonsHeld ^^^ mask) }
  (st1, [btnPkt])

/-- Send a relative mouse motion event (`LiSendMouseMoveEvent`):
    flushes any pending unreliable absolute position reliably first. -/
def sendRelMove (st : MouseState) (dx dy : Int) : MouseState × List MousePacket :=
  let (st1, flushPkts) := flushReliablePosition st
  let relPkt : MousePacket :=
    { channel := CTRL_CHANNEL_MOUSE
      delivery := .reliable
      payload := .relMove dx dy }
  (st1, flushPkts ++ [relPkt])

/-- Idle settle timer handler: flushes the exact last coordinates reliably and clears `pendingSettle`. -/
def onSettleTimer (st : MouseState) : MouseState × List MousePacket :=
  flushReliablePosition st

/-- Every drag move (`buttonsHeld ≠ 0`) emits a single reliable packet on `CTRL_CHANNEL_MOUSE`
    and leaves `pendingSettle = false`. -/
theorem drag_move_always_reliable (st : MouseState) (coords : AbsCoords)
    (hDrag : st.buttonsHeld ≠ 0) :
    (sendAbsMove st coords).2 =
      [{ channel := CTRL_CHANNEL_MOUSE
         delivery := .reliable
         payload := .absMove coords }] ∧
    (sendAbsMove st coords).1.pendingSettle = false := by
  simp [sendAbsMove, hDrag]

/-- Pressing a button while an unreliable hover is pending emits the exact `lastAbs` coordinates
    reliably FIRST, immediately followed by the reliable button press, and clears `pendingSettle`. -/
theorem click_flushes_exact_reliable_coords_first (st : MouseState) (button : Nat)
    (hPending : st.pendingSettle = true) :
    (sendButtonPress st button).2 =
      [{ channel := CTRL_CHANNEL_MOUSE
         delivery := .reliable
         payload := .absMove st.lastAbs },
       { channel := CTRL_CHANNEL_MOUSE
         delivery := .reliable
         payload := .buttonPress button }] ∧
    (sendButtonPress st button).1.pendingSettle = false := by
  simp [sendButtonPress, flushReliablePosition, hPending]

/-- Firing the settle timer when an unreliable hover is pending clears `pendingSettle`
    and emits a single reliable packet with the exact `lastAbs` coordinates. -/
theorem settle_clears_pending_and_emits_exact_coords (st : MouseState)
    (hPending : st.pendingSettle = true) :
    (onSettleTimer st).1.pendingSettle = false ∧
    (onSettleTimer st).2 =
      [{ channel := CTRL_CHANNEL_MOUSE
         delivery := .reliable
         payload := .absMove st.lastAbs }] := by
  simp [onSettleTimer, flushReliablePosition, hPending]

/-- Once settled (`pendingSettle = false`), firing the settle timer again is a no-op. -/
theorem settle_idempotent_when_clean (st : MouseState)
    (hClean : st.pendingSettle = false) :
    onSettleTimer st = (st, []) := by
  simp [onSettleTimer, flushReliablePosition, hClean]

end SecondDesk.MouseProtocol
