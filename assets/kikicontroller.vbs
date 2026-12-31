' kikicontroller.vbs -- loader and machine script for Kiki tables.
' The plugin adds it to the table script when the table creates its
' Kiki.Controller; a copy beside the table takes precedence.
' docs/table-script.md is the table author guide.

' ===========================================================================
' Loader -- the controller.vbs role
' ===========================================================================

' Names a table or a ported script may already declare: ExecuteGlobal with the error swallowed, so theirs wins.
Sub KikiDeclare(code)
	On Error Resume Next
	ExecuteGlobal code
	On Error Goto 0
End Sub

KikiDeclare "Const DOFContactors = 1 : Const DOFKnocker = 2 : Const DOFChimes = 3 : Const DOFBell = 4 : Const DOFGear = 5 : Const DOFShaker = 6 : Const DOFFlippers = 7 : Const DOFTargets = 8 : Const DOFDropTargets = 9 : Const DOFOff = 0 : Const DOFOn = 1 : Const DOFPulse = 2"
KikiDeclare "Dim Controller"
KikiDeclare "Dim B2SController"
KikiDeclare "Dim DOFeffects(9)"
KikiDeclare "Dim B2SOn"
KikiDeclare "Dim B2SOnALT"

Dim KikiProfileId, KikiGameName, KikiController
Dim KikiConnected : KikiConnected = False

Sub KikiDebug(message)
	On Error Resume Next
	Debug.Print "[Kiki] " & CStr(message)
	On Error Goto 0
End Sub

Private Sub LoadCore
	On Error Resume Next
	If VPBuildVersion < 0 Or Err Then
		Dim fso : Set fso = CreateObject("Scripting.FileSystemObject") : Err.Clear
		ExecuteGlobal fso.OpenTextFile("core.vbs", 1).ReadAll    : If Err Then MsgBox "Can't open ""core.vbs""" : Exit Sub
		ExecuteGlobal fso.OpenTextFile("VPMKeys.vbs", 1).ReadAll : If Err Then MsgBox "Can't open ""vpmkeys.vbs""" : Exit Sub
	Else
		ExecuteGlobal GetTextFile("core.vbs")    : If Err Then MsgBox "Can't open ""core.vbs"""    : Exit Sub
		ExecuteGlobal GetTextFile("VPMKeys.vbs") : If Err Then MsgBox "Can't open ""vpmkeys.vbs""" : Exit Sub
	End If
End Sub

Sub LoadKiki(ByVal profileId)
	KikiProfileId = profileId
	KikiGameName = LCase(Replace(profileId, "/", "-"))
	LoadCore
	' core.vbs would switch a template's PulseTimer on from PulseTimer_Init, after Table1_Init
	ExecuteGlobal "Sub PulseTimer_Init : Me.Enabled = False : End Sub"
	KikiSetSystemHelp
	KikiCreateController False
	KikiResolveCabinet
	KikiWarnB2SName
	KikiOpenBackglass
End Sub

Sub KikiCreateController(ByVal showErrors)
	Dim ii
	For ii = 1 To 9 : DOFeffects(ii) = 0 : Next
	On Error Resume Next
	DOFeffects(DOFContactors)  = CInt(Setting("Controller", "DOFContactors"))
	DOFeffects(DOFKnocker)     = CInt(Setting("Controller", "DOFKnocker"))
	DOFeffects(DOFChimes)      = CInt(Setting("Controller", "DOFChimes"))
	DOFeffects(DOFBell)        = CInt(Setting("Controller", "DOFBell"))
	DOFeffects(DOFGear)        = CInt(Setting("Controller", "DOFGear"))
	DOFeffects(DOFShaker)      = CInt(Setting("Controller", "DOFShaker"))
	DOFeffects(DOFFlippers)    = CInt(Setting("Controller", "DOFFlippers"))
	DOFeffects(DOFTargets)     = CInt(Setting("Controller", "DOFTargets"))
	DOFeffects(DOFDropTargets) = CInt(Setting("Controller", "DOFDropTargets"))
	Err.Clear
	On Error Goto 0

	On Error Resume Next
	If Not IsObject(Controller) Then Set Controller = CreateObject("Kiki.Controller")
	If Err.Number <> 0 Or Not IsObject(Controller) Then
		Err.Clear
		If showErrors Then MsgBox "Kiki: couldn't create Kiki.Controller." & vbNewLine & _
			"Is the Kiki VPX plugin enabled (VPinballX.ini [Plugin.Kiki] Enable = 1)?"
		On Error Goto 0
		Exit Sub
	End If
	Controller.ProfileId = KikiProfileId
	If Err.Number <> 0 Then
		If showErrors Then MsgBox "Kiki: controller rejected the game identity." & _
			vbNewLine & Err.Description
		Err.Clear
	End If
	Set KikiController = Controller
	On Error Goto 0
End Sub

Sub KikiStartGame(ByVal showErrors)
	On Error Resume Next
	If Not IsObject(Controller) Then KikiCreateController showErrors
	If Not IsObject(Controller) Then On Error Goto 0 : Exit Sub
	If Not CBool(Controller.Running) Then Controller.Run
	If Err.Number <> 0 Or Not CBool(Controller.Running) Then
		If showErrors Then MsgBox "Kiki: " & KikiProfileId & " did not start." & vbNewLine & _
			"Check that kiki/images/" & KikiGameName & " holds the extracted game image." & _
			vbNewLine & Err.Description
		Err.Clear
	Else
		KikiConnected = True
		' Native inventories become available only after package verification.
		' Resolve still-empty roles now, preserving every explicit table override.
		KikiResolveCabinet
	End If
	On Error Goto 0
End Sub

Sub KikiRestartGame
	On Error Resume Next
	If Not IsObject(KikiController) Then Exit Sub
	KikiController.Stop
	On Error Goto 0
	' Deliver final power-off records before the next session can publish output.
	KikiDispatchSystemSignals
	On Error Resume Next
	BeginModal
	KikiController.Run
	If CBool(KikiController.Running) Then KikiResolveCabinet
	vpmTimer.Reset
	EndModal
	On Error Goto 0
End Sub

' ---- Backglass and DOF ----------------------------------------------------

' Opened by LoadKiki: the B2S plugins find the .directb2s by table file name,
' and DOF events go straight to the controller, so no B2S name is set.
Sub KikiOpenBackglass()
	On Error Resume Next
	' IsObject(Nothing) is True, so a failed earlier attempt must not look like a live server
	If IsObject(B2SController) Then
		If Not B2SController Is Nothing Then
			On Error Goto 0
			Exit Sub
		End If
	End If
	Set B2SController = CreateObject("B2S.Server")
	If Err.Number <> 0 Or Not IsObject(B2SController) Then
		Err.Clear
		Set B2SController = Nothing
		On Error Goto 0
		Exit Sub
	End If
	If Not B2SController Is Nothing Then B2SController.Run()
	Err.Clear
	On Error Goto 0
End Sub

Sub KikiWarn(message)
	KikiDebug message
	On Error Resume Next
	If IsObject(KikiController) Then KikiController.LogWarning message
	Err.Clear
	On Error Goto 0
End Sub

Sub KikiWarnB2SName()
	Dim name : name = ""
	On Error Resume Next
	name = B2ScGameName
	Err.Clear
	On Error Goto 0
	If Len(name & "") > 0 Then KikiWarn "B2ScGameName is not needed and is ignored: LoadKiki opens the backglass (found by table file name) and DOF reads its kiki_<controller id> config row"
End Sub

Sub KikiStartBackglass()
	KikiWarn "KikiStartBackglass is not needed: LoadKiki opens the backglass; remove the call"
End Sub

' Not named DOF: a table-level Sub DOF must be able to shadow the stub below.
Sub KikiDOF(dofEvent, dofState)
	If Not IsObject(KikiController) Then Exit Sub
	On Error Resume Next
	If dofState = DOFPulse Then
		KikiController.DOF dofEvent, 1
		KikiController.DOF dofEvent, 0
	ElseIf dofState Then
		KikiController.DOF dofEvent, 1
	Else
		KikiController.DOF dofEvent, 0
	End If
	Err.Clear
	On Error Goto 0
End Sub

Function KikiDOFState(active)
	If active Then
		KikiDOFState = DOFOn
	Else
		KikiDOFState = DOFOff
	End If
End Function

' The controller.vbs helpers a ported table already calls.
Function SoundFX(Sound, Effect)
	If DOFeffects(Effect) = 1 Then
		SoundFX = ""
	Else
		SoundFX = Sound
	End If
End Function

Function SoundFXDOF(Sound, DOFevent, State, Effect)
	If DOFeffects(Effect) = 1 Then
		SoundFXDOF = ""
		DOF DOFevent, State
	ElseIf DOFeffects(Effect) = 2 Then
		SoundFXDOF = Sound
		DOF DOFevent, State
	Else
		SoundFXDOF = Sound
	End If
End Function

Function SoundFXDOFALT(Sound, DOFevent, State, Effect)
	If DOFeffects(Effect) = 1 Then
		SoundFXDOFALT = ""
		DOFALT DOFevent, State
	ElseIf DOFeffects(Effect) = 2 Then
		SoundFXDOFALT = Sound
		DOFALT DOFevent, State
	Else
		SoundFXDOFALT = Sound
	End If
End Function

Sub DOF(DOFevent, State) : KikiDOF DOFevent, State : End Sub
Sub DOFALT(DOFevent, State) : KikiDOF DOFevent, State : End Sub

' ===========================================================================
' Machine script
' ===========================================================================

' ---- Cabinet switches -----------------------------------------------------

' Resolved from the profile by LoadKiki; a table overrides one by assigning it afterwards.
Dim swStartButton, swTournament, swTilt, swSlamTilt, swCoin1, swCoin2, swCoin3, swCoin4
Dim swEnter, swUp, swDown, swCancel, swLLFlip, swLRFlip, swULFlip, swURFlip, swLockbar

' A number, a string id ("C9"), or Empty when the profile has no such switch.
Function KikiCabinetId(role)
	Dim id : id = ""
	KikiCabinetId = Empty
	If Not IsObject(Controller) Then Exit Function
	On Error Resume Next
	id = Controller.CabinetSwitch(role)
	If Err.Number <> 0 Then id = "" : Err.Clear
	On Error Goto 0
	If Len(id) = 0 Then Exit Function
	If IsNumeric(id) Then KikiCabinetId = CInt(id) Else KikiCabinetId = id
End Function

Sub KikiResolveCabinet
	If IsEmpty(swStartButton) Then swStartButton = KikiCabinetId("start")
	If IsEmpty(swTournament)  Then swTournament  = KikiCabinetId("tournament")
	If IsEmpty(swTilt)        Then swTilt        = KikiCabinetId("tilt")
	If IsEmpty(swSlamTilt)    Then swSlamTilt    = KikiCabinetId("slam")
	If IsEmpty(swCoin1)       Then swCoin1       = KikiCabinetId("coin1")
	If IsEmpty(swCoin2)       Then swCoin2       = KikiCabinetId("coin2")
	If IsEmpty(swCoin3)       Then swCoin3       = KikiCabinetId("coin3")
	If IsEmpty(swCoin4)       Then swCoin4       = KikiCabinetId("coin4")
	If IsEmpty(swEnter)       Then swEnter       = KikiCabinetId("service_select")
	If IsEmpty(swUp)          Then swUp          = KikiCabinetId("service_plus")
	If IsEmpty(swDown)        Then swDown        = KikiCabinetId("service_minus")
	If IsEmpty(swCancel)      Then swCancel      = KikiCabinetId("service_back")
	If IsEmpty(swLLFlip)      Then swLLFlip      = KikiCabinetId("flipper_left")
	If IsEmpty(swLRFlip)      Then swLRFlip      = KikiCabinetId("flipper_right")
	If IsEmpty(swULFlip)      Then swULFlip      = KikiCabinetId("flipper_upper_left")
	If IsEmpty(swURFlip)      Then swURFlip      = KikiCabinetId("flipper_upper_right")
	If IsEmpty(swLockbar)     Then swLockbar     = KikiCabinetId("lockbar")
End Sub

' Empty is not driven and reports the key as unhandled, so the table can bind it itself.
Function KikiSw(switchId, closed)
	KikiSw = False
	If IsEmpty(switchId) Then Exit Function
	If Len(switchId & "") = 0 Then Exit Function
	If Not IsObject(Controller) Then Exit Function
	If IsNumeric(switchId) Then
		Controller.Switch(CInt(switchId)) = CBool(closed)
	Else
		Controller.SetSwitchById CStr(switchId), CBool(closed)
	End If
	KikiSw = True
End Function

Function KikiPulse(switchId)
	KikiPulse = False
	If IsEmpty(switchId) Then Exit Function
	If Len(switchId & "") = 0 Then Exit Function
	If Not IsObject(Controller) Then Exit Function
	If IsNumeric(switchId) Then
		Controller.PulseSwitch CInt(switchId)
	Else
		Controller.PulseSwitchById CStr(switchId)
	End If
	KikiPulse = True
End Function

Sub KikiCoinSound
	Dim coinSound
	On Error Resume Next
	coinSound = Eval("SCoin")
	If Err.Number <> 0 Then coinSound = Empty : Err.Clear
	On Error Goto 0
	If Not IsEmpty(coinSound) Then PlaySound coinSound
End Sub

' ---- Keys -----------------------------------------------------------------

Sub KikiSetSystemHelp
	vpmSystemHelp = "Kiki keys:" & vbNewLine & _
		vpmKeyName(keyInsertCoin1) & vbTab & "Insert Coin #1" & vbNewLine & _
		vpmKeyName(keyInsertCoin2) & vbTab & "Insert Coin #2" & vbNewLine & _
		vpmKeyName(keyInsertCoin3) & vbTab & "Insert Coin #3" & vbNewLine & _
		vpmKeyName(keyInsertCoin4) & vbTab & "Insert Coin #4" & vbNewLine & _
		vpmKeyName(keyCancel)      & vbTab & "Service Back"   & vbNewLine & _
		vpmKeyName(keyDown)        & vbTab & "Service Minus"  & vbNewLine & _
		vpmKeyName(keyUp)          & vbTab & "Service Plus"   & vbNewLine & _
		vpmKeyName(keyEnter)       & vbTab & "Service Select" & vbNewLine & _
		vpmKeyName(keySlamDoorHit) & vbTab & "Slam Tilt"      & vbNewLine & _
		vpmKeyName(keyReset)       & vbTab & "Restart the machine"
End Sub

' True when the key drove a cabinet switch; flipper keys return False so the table still flips.
Function vpmKeyDown(ByVal keycode)
	vpmKeyDown = True
	Select Case keycode
		Case LeftFlipperKey
			KikiSw swLLFlip, True : vpmKeyDown = False
			If keycode = StagedLeftFlipperKey Then KikiSw swULFlip, True
		Case RightFlipperKey
			KikiSw swLRFlip, True : vpmKeyDown = False
			If keycode = StagedRightFlipperKey Then KikiSw swURFlip, True
		Case StagedLeftFlipperKey  KikiSw swULFlip, True : vpmKeyDown = False
		Case StagedRightFlipperKey KikiSw swURFlip, True : vpmKeyDown = False
		Case keyInsertCoin1  vpmKeyDown = KikiPulse(swCoin1) : If vpmKeyDown Then KikiCoinSound
		Case keyInsertCoin2  vpmKeyDown = KikiPulse(swCoin2) : If vpmKeyDown Then KikiCoinSound
		Case keyInsertCoin3  vpmKeyDown = KikiPulse(swCoin3) : If vpmKeyDown Then KikiCoinSound
		Case keyInsertCoin4  vpmKeyDown = KikiPulse(swCoin4) : If vpmKeyDown Then KikiCoinSound
		Case StartGameKey    vpmKeyDown = KikiSw(swStartButton, True)
		Case keyFront        vpmKeyDown = KikiSw(swTournament, True)
		Case LockbarKey      vpmKeyDown = KikiSw(swLockbar, True)
		Case keyCancel       vpmKeyDown = KikiSw(swCancel, True)
		Case keyDown         vpmKeyDown = KikiSw(swDown, True)
		Case keyUp           vpmKeyDown = KikiSw(swUp, True)
		Case keyEnter        vpmKeyDown = KikiSw(swEnter, True)
		Case keySlamDoorHit  vpmKeyDown = KikiSw(swSlamTilt, True)
		Case keyBangBack     vpmNudge.DoMechTilt
		Case Else            vpmKeyDown = False
	End Select
End Function

Function vpmKeyUp(ByVal keycode)
	vpmKeyUp = True
	Select Case keycode
		Case LeftFlipperKey
			KikiSw swLLFlip, False : vpmKeyUp = False
			If keycode = StagedLeftFlipperKey Then KikiSw swULFlip, False
		Case RightFlipperKey
			KikiSw swLRFlip, False : vpmKeyUp = False
			If keycode = StagedRightFlipperKey Then KikiSw swURFlip, False
		Case StagedLeftFlipperKey  KikiSw swULFlip, False : vpmKeyUp = False
		Case StagedRightFlipperKey KikiSw swURFlip, False : vpmKeyUp = False
		Case StartGameKey    vpmKeyUp = KikiSw(swStartButton, False)
		Case keyFront        vpmKeyUp = KikiSw(swTournament, False)
		Case LockbarKey      vpmKeyUp = KikiSw(swLockbar, False)
		Case keyCancel       vpmKeyUp = KikiSw(swCancel, False)
		Case keyDown         vpmKeyUp = KikiSw(swDown, False)
		Case keyUp           vpmKeyUp = KikiSw(swUp, False)
		Case keyEnter        vpmKeyUp = KikiSw(swEnter, False)
		Case keySlamDoorHit  vpmKeyUp = KikiSw(swSlamTilt, False)
		Case keyShowKeys     vpmShowHelp
		Case keyReset        KikiRestartGame
		Case keyAddBall      vpmAddBall
		Case keyShowOpts, keyShowDips
		Case Else            vpmKeyUp = False
	End Select
End Function

' ---- Init / exit ----------------------------------------------------------

' Forward VPX pause events while preserving handlers supplied by the table.
Sub KikiInit(aTable)
	Dim tableName : tableName = aTable.Name
	On Error Resume Next
	If Not IsObject(GetRef(tableName & "_Paused")) Or Err Then Err.Clear : ExecuteGlobal "Sub " & tableName & "_Paused : Controller.Pause = True : End Sub"
	If Not IsObject(GetRef(tableName & "_UnPaused")) Or Err Then Err.Clear : ExecuteGlobal "Sub " & tableName & "_UnPaused : Controller.Pause = False : End Sub"
	If Not IsObject(GetRef(tableName & "_Exit")) Or Err Then Err.Clear : ExecuteGlobal "Sub " & tableName & "_Exit : KikiExit : End Sub"
	Err.Clear
	On Error Goto 0
	' vpmInit resets UseModSol unless the controller reports a VPinMAME version with SolMask
	' Left undefined, core.vbs's timer drains ChangedLamps too and races the table's own lamp timer.
	If IsEmpty(Eval("UseLamps")) Then ExecuteGlobal "Dim UseLamps : UseLamps = 0"
	Dim modSol : modSol = UseModSol
	UseModSol = 0
	vpmInit aTable
	UseModSol = modSol
	If IsEmpty(MotorCallback) Then Set MotorCallback = GetRef("KikiTick")
End Sub

' ---- Poll timer -----------------------------------------------------------

Sub KikiTimer_Init : Me.Interval = PinMAMEInterval : Me.Enabled = True : End Sub
Sub KikiTimer_Timer : PinMAMETimer_Timer : End Sub

Sub KikiExit
	On Error Resume Next
	KikiSw swLLFlip, False : KikiSw swLRFlip, False
	KikiSw swULFlip, False : KikiSw swURFlip, False
	KikiSw swStartButton, False : KikiSw swTournament, False : KikiSw swLockbar, False
	KikiSw swEnter, False : KikiSw swUp, False : KikiSw swDown, False : KikiSw swCancel, False
	If IsObject(Controller) Then Controller.Stop
	On Error Goto 0
	KikiDispatchSystemSignals
End Sub

' MotorCallback; also paces vpmTimer at core.vbs's 40 ms tick in place of a PulseTimer.
Const KikiVpmTickMs = 40
Dim KikiVpmTickLast : KikiVpmTickLast = 0

Sub KikiTick
	Dim ii, eosClosed, energized
	If GameTime - KikiVpmTickLast >= KikiVpmTickMs Then
		KikiVpmTickLast = GameTime
		vpmTimer.Update
	End If
	For ii = 0 To KikiEosCount - 1
		eosClosed = Not KikiFlipperAtEnd(KikiEosFlippers(ii))
		If IsEmpty(KikiEosClosed(ii)) Or eosClosed <> KikiEosClosed(ii) Then
			KikiEosClosed(ii) = eosClosed
			KikiSw KikiEosSwitches(ii), eosClosed
		End If
	Next
	KikiDispatchCoils
	KikiDispatchSystemSignals
	For ii = 0 To KikiHiSolCount - 1
		energized = (Controller.Solenoid(KikiHiSolNums(ii)) <> 0)
		If energized <> KikiHiSolLast(ii) Then
			KikiHiSolLast(ii) = energized
			Call KikiHiSolRefs(ii)(energized)
		End If
	Next
End Sub

' ---- Drivers beyond core.vbs's SolCallback table ---------------------------

' SolCallback stops at driver 68; higher drivers are followed through Solenoid(n) from the tick.
Dim KikiHiSolNums(), KikiHiSolRefs(), KikiHiSolLast()
Dim KikiHiSolCount : KikiHiSolCount = 0

Sub KikiAddSolenoid(driver, subName)
	On Error Resume Next
	Dim callback : Set callback = GetRef(subName)
	If Err.Number <> 0 Then
		KikiDebug "KikiAddSolenoid " & driver & ": no Sub named " & subName
		Err.Clear
		On Error Goto 0
		Exit Sub
	End If
	On Error Goto 0
	ReDim Preserve KikiHiSolNums(KikiHiSolCount)
	ReDim Preserve KikiHiSolRefs(KikiHiSolCount)
	ReDim Preserve KikiHiSolLast(KikiHiSolCount)
	KikiHiSolNums(KikiHiSolCount) = driver
	Set KikiHiSolRefs(KikiHiSolCount) = callback
	KikiHiSolLast(KikiHiSolCount) = False
	KikiHiSolCount = KikiHiSolCount + 1
End Sub

' ---- Opt-in drive events (all manual driver IDs) --------------------------

Dim KikiCoilNums(), KikiCoilRefs()
Dim KikiCoilCount : KikiCoilCount = 0

Sub KikiAddCoil(driver, subName)
	If Not IsNumeric(driver) Then Err.Raise 5, "KikiAddCoil", "Driver must be an integer from 0 to 511"
	If driver < 0 Or driver > 511 Or Fix(driver) <> driver Then Err.Raise 5, "KikiAddCoil", "Driver must be an integer from 0 to 511"
	Dim callback, ii : Set callback = GetRef(subName)
	' A missing new property on an older plugin fails here instead of silently losing events.
	Controller.CoilEventsEnabled = True
	For ii = 0 To KikiCoilCount - 1
		If KikiCoilNums(ii) = driver Then
			Set KikiCoilRefs(ii) = callback
			Exit Sub
		End If
	Next
	ReDim Preserve KikiCoilNums(KikiCoilCount)
	ReDim Preserve KikiCoilRefs(KikiCoilCount)
	KikiCoilNums(KikiCoilCount) = CLng(driver)
	Set KikiCoilRefs(KikiCoilCount) = callback
	KikiCoilCount = KikiCoilCount + 1
End Sub

Sub KikiDispatchCoils
	If KikiCoilCount = 0 Then Exit Sub
	Dim events, row, ii
	events = Controller.CoilEvents
	If IsEmpty(events) Then Exit Sub
	For row = 0 To UBound(events, 1)
		For ii = 0 To KikiCoilCount - 1
			If KikiCoilNums(ii) = events(row, 0) Then
				Call KikiCoilRefs(ii)(events(row, 1), events(row, 2), (events(row, 3) And 1) <> 0)
				Exit For
			End If
		Next
	Next
End Sub

' ---- Opt-in typed native-system outputs ----------------------------------
' Keep one queue reader for the table. Addresses include kind and controller;
' equal device numbers on different boards are unrelated physical outputs.
Dim KikiSystemSignalRefs
Dim KikiSystemSignalCount : KikiSystemSignalCount = 0

Function KikiSystemSignalKey(kind, controllerId, number)
	Dim value
	For Each value In Array(kind, controllerId, number)
		If Not IsNumeric(value) Then Err.Raise 5, "KikiAddSystemSignal", "Output addresses must be unsigned integers"
		If CDbl(value) < 0 Or CDbl(value) > 4294967295.0 Then Err.Raise 5, "KikiAddSystemSignal", "Output address is out of range"
		If CDbl(value) <> Fix(CDbl(value)) Then Err.Raise 5, "KikiAddSystemSignal", "Output addresses must be integers"
	Next
	If CDbl(kind) < 1 Or CDbl(kind) > 6 Then Err.Raise 5, "KikiAddSystemSignal", "Unsupported output kind"
	' Pack common addresses into a Long. Wider addresses keep the full
	' unsigned range, including controller and device IDs above 2^31.
	If CDbl(controllerId) < 128 And CDbl(number) < 16384 Then
		KikiSystemSignalKey = CLng(kind) * 2097152 + CLng(controllerId) * 16384 + CLng(number)
	Else
		KikiSystemSignalKey = CStr(CDbl(kind)) & ":" & CStr(CDbl(controllerId)) & ":" & CStr(CDbl(number))
	End If
End Function

Sub KikiAddSystemSignal(kind, controllerId, number, subName)
	Dim key, callback
	key = KikiSystemSignalKey(kind, controllerId, number)
	Set callback = GetRef(subName)
	If KikiSystemSignalCount = 0 Then Set KikiSystemSignalRefs = CreateObject("Scripting.Dictionary")
	' Replacing a handler never adds a second physical response to the same event.
	Set KikiSystemSignalRefs(key) = callback
	KikiSystemSignalCount = KikiSystemSignalRefs.Count
End Sub

Sub KikiDispatchSystemSignals
	If KikiSystemSignalCount = 0 Then Exit Sub
	Dim events, row, key, callback
	events = Controller.SystemSignals
	If IsEmpty(events) Then Exit Sub
	For row = 0 To UBound(events, 1)
		' Native rows are validated doubles. Avoid allocating strings per light.
		If events(row, 1) < 128 And events(row, 2) < 16384 Then
			key = CLng(events(row, 0) * 2097152 + events(row, 1) * 16384 + events(row, 2))
		Else
			key = CStr(events(row, 0)) & ":" & CStr(events(row, 1)) & ":" & CStr(events(row, 2))
		End If
		If KikiSystemSignalRefs.Exists(key) Then
			Set callback = KikiSystemSignalRefs(key)
			' Preserve delivery order, repeated commands, units and event times.
			' In particular, do not collapse two edges delivered in one batch.
			Call callback(events(row, 0), events(row, 1), events(row, 2), events(row, 3), _
				events(row, 4), events(row, 5), events(row, 6), events(row, 7), events(row, 8))
		End If
	Next
End Sub

' ---- Optional immediate player flippers ---------------------------------
' One adapter owns each registered flipper's existing Boolean physics handler.
' It never drains a queue or replaces switch/EOS reporting. See table-script.md.
Class KikiFastFlipper
	Private m_switchId, m_driverId, m_physicsCallback, m_buttonClosed, m_nativeOutputEnabled, m_outputEnabled
	Private m_fastEnabled, m_blockNativeOutput, m_rulePermission, m_ruleObservedAtMs, m_haveRulePermission
	Public Sub Init(switchId, driverId, callbackName)
		m_switchId = CLng(switchId)
		m_driverId = CLng(driverId)
		Set m_physicsCallback = GetRef(callbackName)
		m_buttonClosed = False
		m_nativeOutputEnabled = False
		m_outputEnabled = False
		m_fastEnabled = False
		m_blockNativeOutput = False
		m_haveRulePermission = False
		' Declare table support independently of the saved preference or current
		' rule permission. Older plugins lack this presentation-only API.
		On Error Resume Next
		Controller.ConfigureFastFlippers True
		Err.Clear
		On Error GoTo 0
	End Sub
	Private Sub Apply(enabled)
		enabled = CBool(enabled)
		If enabled = m_outputEnabled Then Exit Sub
		m_outputEnabled = enabled
		Call m_physicsCallback(enabled)
	End Sub
	Public Property Get Active
		Active = m_fastEnabled
	End Property
	Public Sub Key(closed)
		m_buttonClosed = CBool(closed)
		If Not m_buttonClosed And m_fastEnabled Then
			m_blockNativeOutput = True
			Apply False ' Release never waits for runtime admission or confirmation.
		End If
		If m_buttonClosed Then m_blockNativeOutput = False
		Update
	End Sub
	Public Sub Coil(enabled)
		m_nativeOutputEnabled = CBool(enabled)
		If Not m_nativeOutputEnabled Then m_blockNativeOutput = False
		Update
	End Sub
	Public Sub Reset
		If m_buttonClosed Then KikiSw m_switchId, False
		m_buttonClosed = False
		m_nativeOutputEnabled = False
		m_fastEnabled = False
		m_blockNativeOutput = True
		m_haveRulePermission = False
		Apply False
	End Sub
	Public Sub Update
		Dim fastFlippersRequested, runtimeRunning, rulePermission, wasFastEnabled
		fastFlippersRequested = False
		runtimeRunning = False
		rulePermission = -1
		' Only capability probing is error-tolerant; physics callback errors stay visible.
		On Error Resume Next
		runtimeRunning = Controller.Running
		fastFlippersRequested = Controller.FastFlippersRequested
		If runtimeRunning And fastFlippersRequested Then rulePermission = Controller.GetSwitchRule(m_switchId, m_driverId)
		If Err.Number <> 0 Then
			rulePermission = -1
			Err.Clear
		End If
		On Error GoTo 0
		If Not runtimeRunning Then
			Reset
			Exit Sub
		End If
		wasFastEnabled = m_fastEnabled
		If rulePermission >= 0 Then
			m_rulePermission = rulePermission
			m_ruleObservedAtMs = GameTime
			m_haveRulePermission = True
		ElseIf fastFlippersRequested And m_haveRulePermission Then
			' A busy read may bridge at most 50ms; explicit disarm never gets a grace period.
			If GameTime >= m_ruleObservedAtMs And GameTime - m_ruleObservedAtMs <= 50 Then rulePermission = m_rulePermission
		End If
		m_fastEnabled = fastFlippersRequested And rulePermission = 1
		If m_fastEnabled Then
			Apply m_buttonClosed
		ElseIf fastFlippersRequested And rulePermission = 0 Then
			' Explicit disarm beats late coil acknowledgements, including a new
			' on edge after an off edge in the same drained output batch.
			m_blockNativeOutput = True
			Apply False
		Else
			If wasFastEnabled And rulePermission = 0 Then m_blockNativeOutput = True
			If rulePermission = 2 Then m_blockNativeOutput = False ' Explicit CPU drive owns this pulse.
			Apply m_nativeOutputEnabled And Not m_blockNativeOutput
		End If
	End Sub
End Class

' ---- Flipper EOS ----------------------------------------------------------

' Spike EOS contacts rest closed, open at end of stroke, and close on return.
Dim KikiEosFlippers(), KikiEosSwitches(), KikiEosClosed()
Dim KikiEosCount : KikiEosCount = 0

Sub KikiAddFlipperEos(flipper, swNo)
	ReDim Preserve KikiEosFlippers(KikiEosCount)
	ReDim Preserve KikiEosSwitches(KikiEosCount)
	ReDim Preserve KikiEosClosed(KikiEosCount)
	Set KikiEosFlippers(KikiEosCount) = flipper
	KikiEosSwitches(KikiEosCount) = swNo
	KikiEosClosed(KikiEosCount) = Empty
	KikiEosCount = KikiEosCount + 1
End Sub

Function KikiFlipperAtEnd(flipper)
	KikiFlipperAtEnd = False
	On Error Resume Next
	KikiFlipperAtEnd = Abs(flipper.CurrentAngle - flipper.EndAngle) <= 2
	If Err.Number <> 0 Then KikiFlipperAtEnd = False : Err.Clear
	On Error Goto 0
End Function
