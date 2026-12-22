namespace SecondDesk.MstscExtensions

/-! ### WebDAV Path Segment Normalization -/

/-- Process one raw path segment against a reversed stack of normalized segments.
    Empty and `"."` segments are ignored; `".."` pops one level or fails (`none`) at root. -/
def normalizeStep (acc : List String) (seg : String) : Option (List String) :=
  if seg == "" || seg == "." then
    some acc
  else if seg == ".." then
    match acc with
    | [] => none
    | _ :: rest => some rest
  else
    some (seg :: acc)

/-- Tail-recursive helper traversing segments left-to-right. -/
def normalizeAux : List String → List String → Option (List String)
  | acc, [] => some acc.reverse
  | acc, seg :: rest =>
    match normalizeStep acc seg with
    | none => none
    | some acc' => normalizeAux acc' rest

/-- Normalize a list of WebDAV path segments.
    Returns `none` if any prefix attempts to traverse above the share root. -/
def normalizePath (segs : List String) : Option (List String) :=
  normalizeAux [] segs

/-- Net directory depth change of one segment. -/
def segDelta (seg : String) : Int :=
  if seg == "" || seg == "." then 0
  else if seg == ".." then -1
  else 1

/-- Net directory depth of a list of segments. -/
def pathDepth : List String → Int
  | [] => 0
  | s :: rest => segDelta s + pathDepth rest

private def CleanSegments (xs : List String) : Prop :=
  ∀ s ∈ xs, s ≠ ".." ∧ s ≠ "." ∧ s ≠ ""

private theorem normalizeStep_clean {acc acc' : List String} {seg : String}
    (hClean : CleanSegments acc) (hStep : normalizeStep acc seg = some acc') :
    CleanSegments acc' := by
  unfold normalizeStep at hStep
  split at hStep
  · injection hStep with hEq
    subst hEq
    exact hClean
  · split at hStep
    · cases acc with
      | nil => simp at hStep
      | cons _ rest =>
        simp only [Option.some.injEq] at hStep
        subst hStep
        intro s hs
        exact hClean s (List.mem_cons_of_mem _ hs)
    · injection hStep with hEq
      subst hEq
      rename_i hNotEmptyDot hNotParent
      intro s hs
      cases hs with
      | head =>
        simp only [Bool.or_eq_true, beq_iff_eq, not_or] at hNotEmptyDot
        simp only [beq_iff_eq] at hNotParent
        exact ⟨hNotParent, hNotEmptyDot.2, hNotEmptyDot.1⟩
      | tail _ hMem =>
        exact hClean s hMem

private theorem normalizeAux_clean :
    ∀ (segs acc out : List String),
      CleanSegments acc →
      normalizeAux acc segs = some out →
      CleanSegments out
  | [], acc, out, hClean, h => by
    simp only [normalizeAux, Option.some.injEq] at h
    subst h
    intro s hs
    exact hClean s (List.mem_reverse.mp hs)
  | seg :: rest, acc, out, hClean, h => by
    simp only [normalizeAux] at h
    cases hStep : normalizeStep acc seg with
    | none => simp [hStep] at h
    | some acc' =>
      simp only [hStep] at h
      exact normalizeAux_clean rest acc' out (normalizeStep_clean hClean hStep) h

private theorem normalizeStep_depth {acc acc' : List String} {seg : String}
    (hStep : normalizeStep acc seg = some acc') :
    (acc'.length : Int) = (acc.length : Int) + segDelta seg := by
  unfold normalizeStep at hStep
  unfold segDelta
  cases h1 : (seg == "" || seg == ".")
  · simp only [h1, Bool.false_eq_true, ↓reduceIte] at hStep ⊢
    cases h2 : (seg == "..")
    · simp only [h2, Bool.false_eq_true, ↓reduceIte, Option.some.injEq] at hStep ⊢
      subst hStep
      simp only [List.length_cons]
      omega
    · simp only [h2, ↓reduceIte] at hStep ⊢
      cases acc with
      | nil => simp at hStep
      | cons _ rest =>
        simp only [Option.some.injEq] at hStep
        subst hStep
        simp only [List.length_cons]
        omega
  · simp only [h1, ↓reduceIte, Option.some.injEq] at hStep ⊢
    subst hStep
    omega

private theorem normalizeAux_prefix_nonneg :
    ∀ (p q acc out : List String),
      normalizeAux acc (p ++ q) = some out →
      0 ≤ (acc.length : Int) + pathDepth p
  | [], _, acc, _, _ => by
    simp only [pathDepth]
    omega
  | seg :: p', q, acc, out, h => by
    simp only [List.cons_append, normalizeAux] at h
    cases hStep : normalizeStep acc seg with
    | none => simp [hStep] at h
    | some acc' =>
      simp only [hStep] at h
      have hRec := normalizeAux_prefix_nonneg p' q acc' out h
      have hDepth := normalizeStep_depth hStep
      simp only [pathDepth]
      omega

/-- Normalized WebDAV paths never contain `".."`, `"."`, or empty segments,
    and every prefix stays at non-negative depth (no traversal above root). -/
theorem normalizePath_no_parent_escape (segs out : List String)
    (h : normalizePath segs = some out) :
    (∀ s ∈ out, s ≠ ".." ∧ s ≠ "." ∧ s ≠ "") ∧
    (∀ p q, segs = p ++ q → 0 ≤ pathDepth p) := by
  constructor
  · exact normalizeAux_clean segs [] out (fun _ hs => nomatch hs) h
  · intro p q hEq
    subst hEq
    have hNonNeg := normalizeAux_prefix_nonneg p q [] out h
    simpa using hNonNeg

/-- Any path whose prefix traverses above root (`pathDepth p < 0`) is rejected (`none`). -/
theorem normalizePath_root_escape_none (segs p q : List String)
    (hSplit : segs = p ++ q) (hNeg : pathDepth p < 0) :
    normalizePath segs = none := by
  cases hNorm : normalizePath segs with
  | none => rfl
  | some out =>
    have hNonNeg := (normalizePath_no_parent_escape segs out hNorm).2 p q hSplit
    omega

/-! ### Auto-Reconnect Exponential Backoff & Cancellation -/

/-- Exponential backoff delay clamped to `[base, maxDelay]` when `base ≤ maxDelay`. -/
def backoffDelay (base maxDelay attempt : Nat) : Nat :=
  min (base * (2 ^ attempt)) maxDelay

/-- For any `base ≤ maxDelay` and any `attempt`, `base ≤ backoffDelay base maxDelay attempt ≤ maxDelay`. -/
theorem backoff_bounded (base maxDelay attempt : Nat) (h : base ≤ maxDelay) :
    base ≤ backoffDelay base maxDelay attempt ∧
    backoffDelay base maxDelay attempt ≤ maxDelay := by
  unfold backoffDelay
  constructor
  · have hPow : 1 ≤ 2 ^ attempt := Nat.one_le_two_pow
    have hMul : base ≤ base * (2 ^ attempt) := by
      calc base = base * 1 := (Nat.mul_one base).symm
        _ ≤ base * (2 ^ attempt) := Nat.mul_le_mul_left base hPow
    exact Nat.le_min.mpr ⟨hMul, h⟩
  · exact Nat.min_le_right _ _

/-- Auto-reconnect state machine. -/
inductive ReconnectState where
  | connected
  | waiting (attempt : Nat) (nextDelayMs : Nat)
  | connecting (attempt : Nat)
  | cancelled
deriving DecidableEq, Repr

/-- Events driving the auto-reconnect state machine. -/
inductive ReconnectEvent where
  | disconnect
  | timerExpired
  | connectSucceeded
  | connectFailed
  | userCancel
deriving DecidableEq, Repr

/-- Single transition of the auto-reconnect state machine. -/
def reconnectStep (base maxDelay : Nat) (st : ReconnectState) (ev : ReconnectEvent) :
    ReconnectState :=
  match st, ev with
  | .cancelled, _ => .cancelled
  | _, .userCancel => .cancelled
  | .connected, .disconnect => .waiting 0 (backoffDelay base maxDelay 0)
  | .waiting a _, .timerExpired => .connecting a
  | .connecting _, .connectSucceeded => .connected
  | .connecting a, .connectFailed => .waiting (a + 1) (backoffDelay base maxDelay (a + 1))
  | st, _ => st

/-- Run a sequence of reconnect events. -/
def runReconnect (base maxDelay : Nat) (st : ReconnectState) (evs : List ReconnectEvent) :
    ReconnectState :=
  evs.foldl (reconnectStep base maxDelay) st

private theorem reconnect_cancelled_absorbing (base maxDelay : Nat) (evs : List ReconnectEvent) :
    runReconnect base maxDelay .cancelled evs = .cancelled := by
  induction evs with
  | nil => rfl
  | cons ev rest ih =>
    simp only [runReconnect, List.foldl_cons, reconnectStep]
    exact ih

/-- User cancellation from any state immediately enters `cancelled` and remains terminated
    regardless of any subsequent disconnect, timer, or connection events. -/
theorem user_cancel_terminates (base maxDelay : Nat) (st : ReconnectState)
    (rest : List ReconnectEvent) :
    runReconnect base maxDelay (reconnectStep base maxDelay st .userCancel) rest = .cancelled := by
  have hStep : reconnectStep base maxDelay st .userCancel = .cancelled := by
    cases st <;> rfl
  rw [hStep]
  exact reconnect_cancelled_absorbing base maxDelay rest

/-! ### Privacy Curtain Lifecycle -/

/-- Host monitor privacy curtain state. -/
inductive CurtainState where
  | MonitorsNormal
  | CurtainActive
deriving DecidableEq, Repr

/-- Lifecycle events for the host privacy curtain. -/
inductive CurtainEvent where
  | activate
  | disconnect
  | crashWatchdog
  | stop
deriving DecidableEq, Repr

/-- Teardown events that must always restore physical monitors. -/
def isTeardown : CurtainEvent → Bool
  | .disconnect | .crashWatchdog | .stop => true
  | .activate => false

/-- Privacy curtain state transition. -/
def curtainStep (_st : CurtainState) : CurtainEvent → CurtainState
  | .activate => .CurtainActive
  | .disconnect => .MonitorsNormal
  | .crashWatchdog => .MonitorsNormal
  | .stop => .MonitorsNormal

/-- Run a trace of curtain lifecycle events. -/
def runCurtain (st : CurtainState) (evs : List CurtainEvent) : CurtainState :=
  evs.foldl curtainStep st

/-- Any teardown event (`disconnect`, `crashWatchdog`, or `stop`) from any state
    always restores `MonitorsNormal`. -/
theorem teardown_always_restores (st : CurtainState) (ev : CurtainEvent)
    (h : isTeardown ev = true) :
    curtainStep st ev = .MonitorsNormal := by
  cases ev with
  | activate => contradiction
  | disconnect => rfl
  | crashWatchdog => rfl
  | stop => rfl

/-- Any arbitrary lifecycle trace ending with a teardown event always finishes in `MonitorsNormal`. -/
theorem teardown_trace_always_restores (st : CurtainState) (prefixEvs : List CurtainEvent)
    (td : CurtainEvent) (h : isTeardown td = true) :
    runCurtain st (prefixEvs ++ [td]) = .MonitorsNormal := by
  simp only [runCurtain, List.foldl_append, List.foldl_cons, List.foldl_nil]
  exact teardown_always_restores (prefixEvs.foldl curtainStep st) td h

end SecondDesk.MstscExtensions
