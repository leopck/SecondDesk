namespace SecondDesk.VideoControl

/-- Tuning options matching `productivity_video::bitrate_controller_options_t` in `Sunshine/src/productivity_video.h`. -/
structure BitrateOptions where
  floorPermille : Nat := 250
  floorMinKbps : Nat := 500
  decreasePermille : Nat := 850
  increasePermille : Nat := 50
  emitThresholdPermille : Nat := 50
  decreaseCooldownMs : Nat := 2000
  cleanWindowMs : Nat := 2000
  cleanWindowsBeforeIncrease : Nat := 3
deriving DecidableEq, Repr

/-- Compute floor bitrate exactly as `BitrateController::compute_floor`. -/
def computeFloor (targetKbps : Nat) (opts : BitrateOptions) : Nat :=
  let ratioFloor := targetKbps * opts.floorPermille / 1000
  min (max ratioFloor opts.floorMinKbps) targetKbps

/-- State matching `productivity_video::BitrateController`. -/
structure BitrateController where
  options : BitrateOptions
  target : Nat
  floor : Nat
  current : Nat
  emitted : Nat
  cleanWindows : Nat := 0
  lastDecrease : Option Nat := none
  cleanAnchor : Option Nat := none
deriving DecidableEq, Repr

/-- Create a controller pinned at `target`, matching `BitrateController::BitrateController`. -/
def BitrateController.init (target : Nat) (opts : BitrateOptions := {}) : BitrateController :=
  { options := opts
    target := target
    floor := computeFloor target opts
    current := target
    emitted := target }

/-- Client loss report event fed to `on_loss_report`. -/
structure LossReport where
  lossCount : Int
  intervalMs : Int
  nowMs : Nat
deriving DecidableEq, Repr

private def BitrateController.shouldSkipEmit (ctrl : BitrateController) : Bool :=
  let delta : Int := (ctrl.current : Int) - (ctrl.emitted : Int)
  let absDelta : Int := if delta < 0 then -delta else delta
  let threshold : Int := ((ctrl.emitted * ctrl.options.emitThresholdPermille / 1000 : Nat) : Int)
  let atBound : Bool := ctrl.current == ctrl.target || ctrl.current == ctrl.floor
  delta == 0 || (!atBound && absDelta < threshold)

/-- Helper matching `BitrateController::emit()`. -/
def BitrateController.emit (ctrl : BitrateController) : BitrateController × Option Nat :=
  if ctrl.shouldSkipEmit then
    (ctrl, none)
  else
    ({ ctrl with emitted := ctrl.current }, some ctrl.current)

private def inDecreaseCooldown (ctrl : BitrateController) (nowMs : Nat) : Bool :=
  match ctrl.lastDecrease with
  | some t => nowMs < t + ctrl.options.decreaseCooldownMs
  | none => false

private def inCleanWindow (ctrl : BitrateController) (nowMs : Nat) : Bool :=
  match ctrl.cleanAnchor with
  | some t => nowMs < t + ctrl.options.cleanWindowMs
  | none => false

/-- Pure step function matching `BitrateController::on_loss_report`. -/
def onLossReport (ctrl : BitrateController) (ev : LossReport) : BitrateController × Option Nat :=
  if ev.lossCount < 0 || ev.intervalMs ≤ 0 || ctrl.target == 0 then
    (ctrl, none)
  else if ev.lossCount > 0 then
    let ctrl1 : BitrateController :=
      { ctrl with cleanWindows := 0, cleanAnchor := some ev.nowMs }
    if ctrl.current ≤ ctrl.floor || inDecreaseCooldown ctrl ev.nowMs then
      (ctrl1, none)
    else
      let reduced := ctrl.current * ctrl.options.decreasePermille / 1000
      let newCurrent := max reduced ctrl.floor
      let ctrl2 := { ctrl1 with lastDecrease := some ev.nowMs, current := newCurrent }
      ctrl2.emit
  else
    if ctrl.current ≥ ctrl.target then
      (ctrl, none)
    else if inCleanWindow ctrl ev.nowMs then
      (ctrl, none)
    else
      let nextClean := ctrl.cleanWindows + 1
      let ctrl1 := { ctrl with cleanAnchor := some ev.nowMs, cleanWindows := nextClean }
      if nextClean < ctrl.options.cleanWindowsBeforeIncrease then
        (ctrl1, none)
      else
        let step := max (ctrl.target * ctrl.options.increasePermille / 1000) 1
        let newCurrent := min (ctrl.current + step) ctrl.target
        let ctrl2 := { ctrl1 with current := newCurrent }
        ctrl2.emit

/-- Run an arbitrary trace of loss reports through the controller. -/
def runAimdTrace (ctrl : BitrateController) (evs : List LossReport) : BitrateController :=
  evs.foldl (fun c ev => (onLossReport c ev).1) ctrl

/-- Well-formed controller bounds: `floor ≤ current ≤ target`. -/
def InBounds (ctrl : BitrateController) : Prop :=
  ctrl.floor ≤ ctrl.current ∧ ctrl.current ≤ ctrl.target

theorem init_in_bounds (target : Nat) (opts : BitrateOptions := {}) :
    InBounds (BitrateController.init target opts) := by
  exact ⟨Nat.min_le_right _ _, Nat.le_refl _⟩

/-- With zero loss at the target bitrate, the bitrate stays at `target` and nothing is emitted. -/
theorem zero_loss_preserves_target (ctrl : BitrateController) (ev : LossReport)
    (hAtTarget : ctrl.current = ctrl.target) (hZero : ev.lossCount = 0) :
    (onLossReport ctrl ev).1.current = ctrl.target ∧ (onLossReport ctrl ev).2 = none := by
  unfold onLossReport
  by_cases hGuard : (ev.lossCount < 0 || ev.intervalMs ≤ 0 || ctrl.target == 0) = true
  · simp [hGuard, hAtTarget]
  · have hNotNeg : ¬ (ev.lossCount > 0) := by omega
    simp [hGuard, hNotNeg, hAtTarget]

private theorem emit_preserves_fields (ctrl : BitrateController) :
    (ctrl.emit).1.current = ctrl.current ∧
    (ctrl.emit).1.floor = ctrl.floor ∧
    (ctrl.emit).1.target = ctrl.target ∧
    (ctrl.emit).1.options = ctrl.options := by
  unfold BitrateController.emit
  cases ctrl.shouldSkipEmit <;> exact ⟨rfl, rfl, rfl, rfl⟩

private theorem onLossReport_preserves_config (ctrl : BitrateController) (ev : LossReport) :
    (onLossReport ctrl ev).1.floor = ctrl.floor ∧
    (onLossReport ctrl ev).1.target = ctrl.target ∧
    (onLossReport ctrl ev).1.options = ctrl.options := by
  unfold onLossReport
  cases h1 : (decide (ev.lossCount < 0) || decide (ev.intervalMs ≤ 0) || ctrl.target == 0)
  · simp only [Bool.false_eq_true, ↓reduceIte]
    by_cases h2 : ev.lossCount > 0
    · simp only [h2, ↓reduceIte]
      cases h3 : (decide (ctrl.current ≤ ctrl.floor) || inDecreaseCooldown ctrl ev.nowMs)
      · simp only [Bool.false_eq_true, ↓reduceIte]
        have h := emit_preserves_fields
          { ctrl with
            cleanWindows := 0
            cleanAnchor := some ev.nowMs
            lastDecrease := some ev.nowMs
            current := max (ctrl.current * ctrl.options.decreasePermille / 1000) ctrl.floor }
        exact ⟨h.2.1, h.2.2.1, h.2.2.2⟩
      · simp only [↓reduceIte, and_self]
    · simp only [h2, ↓reduceIte]
      by_cases h4 : ctrl.current ≥ ctrl.target
      · simp only [h4, ↓reduceIte, and_self]
      · simp only [h4, ↓reduceIte]
        cases h5 : inCleanWindow ctrl ev.nowMs
        · simp only [Bool.false_eq_true, ↓reduceIte]
          by_cases h6 : ctrl.cleanWindows + 1 < ctrl.options.cleanWindowsBeforeIncrease
          · simp only [h6, ↓reduceIte, and_self]
          · simp only [h6, ↓reduceIte]
            have h := emit_preserves_fields
              { ctrl with
                cleanAnchor := some ev.nowMs
                cleanWindows := ctrl.cleanWindows + 1
                current := min (ctrl.current + max (ctrl.target * ctrl.options.increasePermille / 1000) 1) ctrl.target }
            exact ⟨h.2.1, h.2.2.1, h.2.2.2⟩
        · simp only [↓reduceIte, and_self]
  · simp only [↓reduceIte, and_self]

/-- A single AIMD step preserves `floor ≤ current ≤ target` (whenever `decreasePermille ≤ 1000`). -/
theorem aimd_step_preserves_bounds (ctrl : BitrateController) (ev : LossReport)
    (hDec : ctrl.options.decreasePermille ≤ 1000)
    (hBounds : InBounds ctrl) :
    InBounds (onLossReport ctrl ev).1 := by
  rcases hBounds with ⟨hFloor, hTarget⟩
  unfold onLossReport InBounds
  cases h1 : (decide (ev.lossCount < 0) || decide (ev.intervalMs ≤ 0) || ctrl.target == 0)
  · simp only [Bool.false_eq_true, ↓reduceIte]
    by_cases h2 : ev.lossCount > 0
    · simp only [h2, ↓reduceIte]
      cases h3 : (decide (ctrl.current ≤ ctrl.floor) || inDecreaseCooldown ctrl ev.nowMs)
      · simp only [Bool.false_eq_true, ↓reduceIte]
        have hEmit := emit_preserves_fields
          { ctrl with
            cleanWindows := 0
            cleanAnchor := some ev.nowMs
            lastDecrease := some ev.nowMs
            current := max (ctrl.current * ctrl.options.decreasePermille / 1000) ctrl.floor }
        rw [hEmit.1, hEmit.2.1, hEmit.2.2.1]
        dsimp only
        have hRedLeCur : ctrl.current * ctrl.options.decreasePermille / 1000 ≤ ctrl.current := by
          calc ctrl.current * ctrl.options.decreasePermille / 1000
              ≤ ctrl.current * 1000 / 1000 :=
                Nat.div_le_div_right (Nat.mul_le_mul_left ctrl.current hDec)
            _ = ctrl.current := Nat.mul_div_cancel ctrl.current (by decide : 0 < 1000)
        have hRedLeTarget : ctrl.current * ctrl.options.decreasePermille / 1000 ≤ ctrl.target :=
          Nat.le_trans hRedLeCur hTarget
        have hFloorLeTarget : ctrl.floor ≤ ctrl.target := Nat.le_trans hFloor hTarget
        exact ⟨Nat.le_max_right _ _, Nat.max_le.mpr ⟨hRedLeTarget, hFloorLeTarget⟩⟩
      · simp only [↓reduceIte]; exact ⟨hFloor, hTarget⟩
    · simp only [h2, ↓reduceIte]
      by_cases h4 : ctrl.current ≥ ctrl.target
      · simp only [h4, ↓reduceIte]; exact ⟨hFloor, hTarget⟩
      · simp only [h4, ↓reduceIte]
        cases h5 : inCleanWindow ctrl ev.nowMs
        · simp only [Bool.false_eq_true, ↓reduceIte]
          by_cases h6 : ctrl.cleanWindows + 1 < ctrl.options.cleanWindowsBeforeIncrease
          · simp only [h6, ↓reduceIte]; exact ⟨hFloor, hTarget⟩
          · simp only [h6, ↓reduceIte]
            have hEmit := emit_preserves_fields
              { ctrl with
                cleanAnchor := some ev.nowMs
                cleanWindows := ctrl.cleanWindows + 1
                current := min (ctrl.current + max (ctrl.target * ctrl.options.increasePermille / 1000) 1) ctrl.target }
            rw [hEmit.1, hEmit.2.1, hEmit.2.2.1]
            dsimp only
            have hFloorLeTarget : ctrl.floor ≤ ctrl.target := Nat.le_trans hFloor hTarget
            have hFloorLeInc : ctrl.floor ≤ ctrl.current + max (ctrl.target * ctrl.options.increasePermille / 1000) 1 :=
              Nat.le_trans hFloor (Nat.le_add_right _ _)
            exact ⟨Nat.le_min.mpr ⟨hFloorLeInc, hFloorLeTarget⟩, Nat.min_le_right _ _⟩
        · simp only [↓reduceIte]; exact ⟨hFloor, hTarget⟩
  · simp only [↓reduceIte]; exact ⟨hFloor, hTarget⟩

/-- Induction over arbitrary event lists: `floor ≤ current ≤ target` holds for every trace. -/
theorem aimd_trace_preserves_bounds (ctrl : BitrateController) (evs : List LossReport)
    (hDec : ctrl.options.decreasePermille ≤ 1000)
    (hBounds : InBounds ctrl) :
    InBounds (runAimdTrace ctrl evs) := by
  induction evs generalizing ctrl with
  | nil => exact hBounds
  | cons ev rest ih =>
    simp only [runAimdTrace, List.foldl_cons]
    have hNextBounds := aimd_step_preserves_bounds ctrl ev hDec hBounds
    have hCfg := onLossReport_preserves_config ctrl ev
    have hNextDec : (onLossReport ctrl ev).1.options.decreasePermille ≤ 1000 := by
      rw [hCfg.2.2]; exact hDec
    exact ih (onLossReport ctrl ev).1 hNextDec hNextBounds

/-! ### Static Screen Refinement Tracker (max 2 repeats) -/

/-- State matching `productivity_video::StaticRefinementTracker` with `max_repeats = 2`,
    augmented with `emittedSinceMotion` to witness total encodes since the last real frame. -/
structure StaticRefinementTracker where
  remaining : Nat := 0
  seenRealFrame : Bool := false
  emittedSinceMotion : Nat := 0
deriving DecidableEq, Repr

/-- Maximum static refinement repeats after motion stops. -/
def maxRefinementRepeats : Nat := 2

def StaticRefinementTracker.init : StaticRefinementTracker := {}

def onRealFrame (_t : StaticRefinementTracker) : StaticRefinementTracker :=
  { remaining := maxRefinementRepeats
    seenRealFrame := true
    emittedSinceMotion := 0 }

def onIdleTimeout (t : StaticRefinementTracker) : StaticRefinementTracker × Bool :=
  if t.remaining = 0 then
    (t, false)
  else
    ({ t with
        remaining := t.remaining - 1
        emittedSinceMotion := t.emittedSinceMotion + 1 }, true)

inductive RefinementEvent where
  | realFrame
  | idleTimeout
deriving DecidableEq, Repr

def stepRefinement (t : StaticRefinementTracker) : RefinementEvent → StaticRefinementTracker
  | .realFrame => onRealFrame t
  | .idleTimeout => (onIdleTimeout t).1

def runRefinementTrace (t : StaticRefinementTracker) (evs : List RefinementEvent) :
    StaticRefinementTracker :=
  evs.foldl stepRefinement t

private def RefinementInv (t : StaticRefinementTracker) : Prop :=
  t.remaining + t.emittedSinceMotion ≤ maxRefinementRepeats

private theorem stepRefinement_preserves_inv (t : StaticRefinementTracker) (ev : RefinementEvent)
    (hInv : RefinementInv t) :
    RefinementInv (stepRefinement t ev) := by
  cases ev with
  | realFrame =>
    simp [stepRefinement, onRealFrame, RefinementInv, maxRefinementRepeats]
  | idleTimeout =>
    simp only [stepRefinement, onIdleTimeout, RefinementInv] at *
    split
    · exact hInv
    · rename_i hNe
      dsimp only
      omega

private theorem runRefinementTrace_preserves_inv (t : StaticRefinementTracker)
    (evs : List RefinementEvent) (hInv : RefinementInv t) :
    RefinementInv (runRefinementTrace t evs) := by
  induction evs generalizing t with
  | nil => exact hInv
  | cons ev rest ih =>
    simp only [runRefinementTrace, List.foldl_cons]
    exact ih (stepRefinement t ev) (stepRefinement_preserves_inv t ev hInv)

/-- Across any arbitrary sequence of frames and idle timeouts starting from `init`,
    at most 2 refinement encodes ever occur since the last motion frame. -/
theorem refinement_count_le_two (evs : List RefinementEvent) :
    (runRefinementTrace StaticRefinementTracker.init evs).emittedSinceMotion ≤ 2 := by
  have hInv : RefinementInv (runRefinementTrace StaticRefinementTracker.init evs) :=
    runRefinementTrace_preserves_inv StaticRefinementTracker.init evs (by simp [RefinementInv, StaticRefinementTracker.init, maxRefinementRepeats])
  unfold RefinementInv maxRefinementRepeats at hInv
  omega

/-- Apply `n` consecutive idle timeouts. -/
def repeatIdle (t : StaticRefinementTracker) : Nat → StaticRefinementTracker
  | 0 => t
  | n + 1 => repeatIdle (onIdleTimeout t).1 n

private theorem repeatIdle_zero_remaining (t : StaticRefinementTracker) (h : t.remaining = 0) :
    ∀ n, (repeatIdle t n).remaining = 0
  | 0 => h
  | n + 1 => by
    have hStep : (onIdleTimeout t).1.remaining = 0 := by
      simp [onIdleTimeout, h]
    exact repeatIdle_zero_remaining (onIdleTimeout t).1 hStep n

/-- After a real frame and 2 idle timeouts, every subsequent idle timeout returns `false`. -/
theorem refinement_stops_after_two (t : StaticRefinementTracker) (extra : Nat) :
    let t0 := onRealFrame t
    let t1 := (onIdleTimeout t0).1
    let t2 := (onIdleTimeout t1).1
    let tk := repeatIdle t2 extra
    (onIdleTimeout tk).2 = false := by
  intro t0 t1 t2 tk
  have hRem2 : t2.remaining = 0 := by
    simp [t2, t1, t0, onRealFrame, onIdleTimeout, maxRefinementRepeats]
  have hRemK : tk.remaining = 0 := repeatIdle_zero_remaining t2 hRem2 extra
  simp [onIdleTimeout, hRemK]

/-- A real frame resets the refinement budget to 2, clears `emittedSinceMotion`,
    and allows the next two idle timeouts to encode again. -/
theorem motion_resets_refinement (t : StaticRefinementTracker) :
    let t0 := onRealFrame t
    let r1 := onIdleTimeout t0
    let r2 := onIdleTimeout r1.1
    t0.remaining = 2 ∧ t0.emittedSinceMotion = 0 ∧ r1.2 = true ∧ r2.2 = true := by
  simp [onRealFrame, onIdleTimeout, maxRefinementRepeats]

end SecondDesk.VideoControl
