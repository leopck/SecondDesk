namespace SecondDesk.ClipboardProtocol

/-- Wire representation entry with numeric kind tag and payload bytes. -/
structure Representation where
  kind : Nat
  payload : List UInt8
deriving DecidableEq, Repr

/-- Base representation kinds supported by RC3 and newer peers (`1..7`). -/
def isBaseKind (k : Nat) : Bool :=
  decide (1 ≤ k ∧ k ≤ 7)

/-- Extended representation kinds supported by newer peers (`8..9`). -/
def isExtKind (k : Nat) : Bool :=
  decide (k = 8 ∨ k = 9)

/-- All known representation kinds (`1..9`). -/
def isKnownKind (k : Nat) : Bool :=
  decide (1 ≤ k ∧ k ≤ 9)

/-- Filter outgoing representations according to peer capability negotiation. -/
def filterForPeer (allowExt : Bool) (reps : List Representation) : List Representation :=
  reps.filter fun r =>
    if allowExt then isKnownKind r.kind else isBaseKind r.kind

/-- When `allowExt = false`, every emitted kind is in `1..7` (hence `≤ 7`). -/
theorem filterForPeer_rc3_compat (reps : List Representation) :
    ∀ r ∈ filterForPeer false reps, 1 ≤ r.kind ∧ r.kind ≤ 7 := by
  intro r hr
  simp only [filterForPeer, Bool.false_eq_true, ↓reduceIte, isBaseKind,
    List.mem_filter, decide_eq_true_eq] at hr
  exact hr.2

/-- Direct corollary: when `allowExt = false`, every emitted kind is `≤ 7`. -/
theorem filterForPeer_rc3_compat_le_seven (reps : List Representation) :
    ∀ r ∈ filterForPeer false reps, r.kind ≤ 7 :=
  fun r hr => (filterForPeer_rc3_compat reps r hr).2

/-- Parser retaining known representations (`1..9`) and skipping unknown kinds (`> 9`). -/
def parseSkipUnknown (wire : List Representation) : List Representation :=
  wire.filter fun r => isKnownKind r.kind

/-- `IntersperseUnknown known wire` holds when `wire` inserts arbitrary unknown (`> 9`)
    representations anywhere into `known`. -/
inductive IntersperseUnknown : List Representation → List Representation → Prop where
  | nil : IntersperseUnknown [] []
  | known (r : Representation) {ks ws : List Representation} :
      isKnownKind r.kind = true →
      IntersperseUnknown ks ws →
      IntersperseUnknown (r :: ks) (r :: ws)
  | unknown (u : Representation) {ks ws : List Representation} :
      u.kind > 9 →
      IntersperseUnknown ks ws →
      IntersperseUnknown ks (u :: ws)

/-- Interspersing unknown kinds (`> 9`) into known representations preserves the parsed result. -/
theorem parseSkipUnknown_preserves_known {known wire : List Representation}
    (h : IntersperseUnknown known wire) :
    parseSkipUnknown wire = known := by
  induction h with
  | nil => rfl
  | known r hKnown _ ih =>
    simp only [parseSkipUnknown, List.filter_cons, hKnown]
    exact congrArg (r :: ·) ih
  | unknown u hGt _ ih =>
    have hNotKnown : isKnownKind u.kind = false := by
      simp only [isKnownKind, decide_eq_false_iff_not]
      omega
    simp only [parseSkipUnknown, List.filter_cons, hNotKnown]
    exact ih

/-! ### Sequence-based Echo Suppression -/

structure EchoState where
  lastRemoteSeq : Option Nat := none
  lastCapturedSeq : Option Nat := none
deriving DecidableEq, Repr

def noteRemoteSequence (st : EchoState) (seq : Nat) : EchoState :=
  { st with lastRemoteSeq := some seq }

def shouldCapture (st : EchoState) (seq : Nat) : Bool :=
  st.lastRemoteSeq != some seq && st.lastCapturedSeq != some seq

theorem no_echo_after_remote_apply (st : EchoState) (seq : Nat) :
    shouldCapture (noteRemoteSequence st seq) seq = false := by
  simp [shouldCapture, noteRemoteSequence]

theorem local_change_after_remote_captures (st : EchoState) (seq seq' : Nat)
    (hNeRemote : seq' ≠ seq) (hNeCap : st.lastCapturedSeq ≠ some seq') :
    shouldCapture (noteRemoteSequence st seq) seq' = true := by
  simp only [shouldCapture, noteRemoteSequence, Bool.and_eq_true, bne_iff_ne]
  exact ⟨fun h => hNeRemote (Option.some.inj h).symm, hNeCap⟩

/-! ### Per-Client Clipboard ACL -/

inductive ClipboardAcl where
  | Off
  | HostToClientOnly
  | Bidirectional
deriving DecidableEq, Repr

inductive TransferDirection where
  | HostToClient
  | ClientToHost
deriving DecidableEq, Repr

def aclAllows (acl : ClipboardAcl) (dir : TransferDirection) : Bool :=
  match acl, dir with
  | .Off, _ => false
  | .HostToClientOnly, .HostToClient => true
  | .HostToClientOnly, .ClientToHost => false
  | .Bidirectional, _ => true

theorem acl_off_blocks_all (dir : TransferDirection) :
    aclAllows .Off dir = false := by
  cases dir <;> rfl

theorem acl_readonly_blocks_client_write :
    aclAllows .HostToClientOnly .ClientToHost = false :=
  rfl

theorem acl_readonly_allows_host_read :
    aclAllows .HostToClientOnly .HostToClient = true :=
  rfl

/-! ### Flight-Window Chunk Pump -/

def chunksPerPass : Nat := 6

structure PumpState where
  remainingChunks : List Nat
  inFlightBytes : Nat
  sentChunks : Nat
deriving DecidableEq, Repr

def pumpStep (maxFlightBytes : Nat) (st : PumpState) : PumpState :=
  match st.remainingChunks with
  | [] => st
  | c :: cs =>
    if st.inFlightBytes + c ≤ maxFlightBytes then
      { remainingChunks := cs
        inFlightBytes := st.inFlightBytes + c
        sentChunks := st.sentChunks + 1 }
    else
      st

def pumpLoop (maxFlightBytes : Nat) : Nat → PumpState → PumpState
  | 0, st => st
  | n + 1, st => pumpLoop maxFlightBytes n (pumpStep maxFlightBytes st)

def pump (maxFlightBytes : Nat) (st : PumpState) : PumpState :=
  pumpLoop maxFlightBytes chunksPerPass st

private theorem pumpStep_preserves_flight_bound (maxFlightBytes : Nat) (st : PumpState)
    (hBound : st.inFlightBytes ≤ maxFlightBytes) :
    (pumpStep maxFlightBytes st).inFlightBytes ≤ maxFlightBytes := by
  cases hRem : st.remainingChunks with
  | nil =>
    simp [pumpStep, hRem, hBound]
  | cons c cs =>
    simp only [pumpStep, hRem]
    split
    · rename_i hFits; exact hFits
    · exact hBound

private theorem pumpLoop_preserves_flight_bound (maxFlightBytes : Nat) :
    ∀ (n : Nat) (st : PumpState),
      st.inFlightBytes ≤ maxFlightBytes →
      (pumpLoop maxFlightBytes n st).inFlightBytes ≤ maxFlightBytes
  | 0, _, hBound => hBound
  | n + 1, st, hBound =>
    pumpLoop_preserves_flight_bound maxFlightBytes n (pumpStep maxFlightBytes st)
      (pumpStep_preserves_flight_bound maxFlightBytes st hBound)

theorem pump_preserves_flight_bound (maxFlightBytes : Nat) (st : PumpState)
    (hBound : st.inFlightBytes ≤ maxFlightBytes) :
    (pump maxFlightBytes st).inFlightBytes ≤ maxFlightBytes :=
  pumpLoop_preserves_flight_bound maxFlightBytes chunksPerPass st hBound

private theorem pumpStep_monotone (maxFlightBytes : Nat) (st : PumpState) :
    (pumpStep maxFlightBytes st).remainingChunks.length ≤ st.remainingChunks.length ∧
    st.sentChunks ≤ (pumpStep maxFlightBytes st).sentChunks := by
  cases hRem : st.remainingChunks with
  | nil => simp [pumpStep, hRem]
  | cons c cs =>
    simp only [pumpStep, hRem]
    split <;> simp [hRem]

private theorem pumpLoop_monotone (maxFlightBytes : Nat) :
    ∀ (n : Nat) (st : PumpState),
      (pumpLoop maxFlightBytes n st).remainingChunks.length ≤ st.remainingChunks.length ∧
      st.sentChunks ≤ (pumpLoop maxFlightBytes n st).sentChunks
  | 0, _ => ⟨Nat.le_refl _, Nat.le_refl _⟩
  | n + 1, st => by
    have h1 := pumpStep_monotone maxFlightBytes st
    have h2 := pumpLoop_monotone maxFlightBytes n (pumpStep maxFlightBytes st)
    exact ⟨Nat.le_trans h2.1 h1.1, Nat.le_trans h1.2 h2.2⟩

private theorem pumpLoop_fixed_point (maxFlightBytes : Nat) :
    ∀ (n : Nat) (st : PumpState),
      pumpStep maxFlightBytes st = st →
      pumpLoop maxFlightBytes n st = st
  | 0, _, _ => rfl
  | n + 1, st, hFix => by
    simp only [pumpLoop, hFix]
    exact pumpLoop_fixed_point maxFlightBytes n st hFix

theorem pump_strictly_advances_or_blocks (maxFlightBytes : Nat) (st : PumpState)
    (c : Nat) (cs : List Nat) (hRem : st.remainingChunks = c :: cs) :
    ((pump maxFlightBytes st).remainingChunks.length < st.remainingChunks.length ∧
     st.sentChunks < (pump maxFlightBytes st).sentChunks) ∨
    (st.inFlightBytes + c > maxFlightBytes ∧ pump maxFlightBytes st = st) := by
  by_cases hFits : st.inFlightBytes + c ≤ maxFlightBytes
  · left
    have hStep :
        pumpStep maxFlightBytes st =
          { remainingChunks := cs
            inFlightBytes := st.inFlightBytes + c
            sentChunks := st.sentChunks + 1 } := by
      simp [pumpStep, hRem, hFits]
    have hMono := pumpLoop_monotone maxFlightBytes 5 (pumpStep maxFlightBytes st)
    have hPump : pump maxFlightBytes st = pumpLoop maxFlightBytes 5 (pumpStep maxFlightBytes st) := rfl
    rw [hPump, hStep] at *
    simp only [hRem, List.length_cons]
    exact ⟨Nat.lt_succ_of_le hMono.1, Nat.lt_of_lt_of_le (Nat.lt_succ_self _) hMono.2⟩
  · right
    have hGt : st.inFlightBytes + c > maxFlightBytes := Nat.lt_of_not_ge hFits
    have hFix : pumpStep maxFlightBytes st = st := by
      simp [pumpStep, hRem, hFits]
    exact ⟨hGt, pumpLoop_fixed_point maxFlightBytes chunksPerPass st hFix⟩

end SecondDesk.ClipboardProtocol
