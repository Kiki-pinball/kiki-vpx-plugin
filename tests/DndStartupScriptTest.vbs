Option Explicit
Dim Controller, Debug, GameTime, TestFailure, TestLiveBalls, TestNextId, Plunger
Const DOFPulse = 2
Sub KikiDOF(id, level)
End Sub
Class TestPlunger
    Public AutoPlunger, Fires
    Private Sub Class_Initialize()
        Fires = 0
    End Sub
    Public Sub Fire()
        Fires = Fires + 1
    End Sub
End Class
Dim DNDInstalledBalls(7), DNDDragonEjectPending, DNDDragonExitReady
Dim DNDHoldPendingTo, DNDTroughPendingTo
Dim sw15, sw16, sw17, sw18, sw19, sw20, sw48
Dim DragonHold1, DragonHold2, DragonHold3, DragonHold4
Class DebugSink
    Public Sub Print(value)
    End Sub
End Class
Class TestBall
    Public ID
End Class
Class TestCatcher
    Public BallCntOver, LastCapturedBall, Creates, Destroys, RefuseRemoval, FailCreate, Kicks
    Private Sub Class_Initialize()
        BallCntOver = 0 : Creates = 0 : Destroys = 0 : Kicks = 0
        Set LastCapturedBall = Nothing
    End Sub
    Public Sub Kick(angle, speed)
        Assert BallCntOver = 1, "only a real occupied trough may kick"
        Kicks = Kicks + 1
        BallCntOver = 0
        Set LastCapturedBall = Nothing
    End Sub
    Public Function CreateBall()
        If FailCreate Then Err.Raise 5, , "simulated native creation failure"
        Dim ball
        Set ball = New TestBall
        TestNextId = TestNextId + 1
        ball.ID = TestNextId
        Set LastCapturedBall = ball
        BallCntOver = BallCntOver + 1
        Creates = Creates + 1
        TestLiveBalls = TestLiveBalls + 1
        Set CreateBall = ball
    End Function
    Public Function DestroyBall()
        If RefuseRemoval Then
            DestroyBall = 0
            Exit Function
        End If
        Assert BallCntOver = 1, "destruction requires one captured ball"
        BallCntOver = 0
        Set LastCapturedBall = Nothing
        TestLiveBalls = TestLiveBalls - 1
        Destroys = Destroys + 1
        DestroyBall = 1
    End Function
End Class
Class TestController
    Public Ready, Count, Flags, Target, Accounted, Complete, TaskId, Unavailable, Writes, Coil1, Coil2, TroughCount, TroughFlags, PlungerCount, PlungerFlags
    Public Function Solenoid(id)
        If id = 1 Then Solenoid = Coil1 Else Solenoid = Coil2
    End Function
    Public Function GetProfileProbe(tag)
        If Unavailable Then Err.Raise 438, , "diagnostic getter missing"
        Dim value
        If tag = "ball_devices_ready" Then
            value = Ready
        Else
            Assert tag = "dragon_lock_accounted", "correct verified accounted probe"
            value = Accounted
        End If
        GetProfileProbe = Array(1, 0, 1, 1, 1, 1, 1, value, value, 0, 2, 2)
    End Function
    Public Function GetStartDiagnostics()
        Dim data(3, 9)
        data(0, 0) = 1 : data(0, 1) = 0 : data(0, 2) = 1
        data(0, 3) = 1 : data(0, 4) = 8 : data(0, 5) = 3
        data(2, 0) = 1 : data(2, 1) = TroughCount : data(2, 2) = 1 : data(2, 3) = TroughFlags
        data(3, 0) = 2 : data(3, 1) = PlungerCount : data(3, 2) = 1 : data(3, 3) = PlungerFlags
        data(1, 0) = 5 : data(1, 1) = Count : data(1, 2) = 1
        data(1, 3) = Flags : data(1, 5) = Target
        GetStartDiagnostics = data
    End Function
    Public Function GetEventQueueDiagnostics()
        Dim data(1, 11)
        data(0, 0) = 1 : data(0, 1) = 0 : data(0, 2) = 1
        data(0, 3) = 1 : data(0, 9) = Complete
        data(1, 0) = TaskId
        GetEventQueueDiagnostics = data
    End Function
    Public Sub SetSwitchBatch(ids, closed)
        Assert UBound(ids) = 4 And UBound(closed) = 4, "same-node five-contact census"
        Assert closed(0) = (DragonHold1.BallCntOver > 0), "44 reflects occupancy"
        Assert closed(1) = (DragonHold2.BallCntOver > 0), "45 reflects occupancy"
        Assert closed(2) = (DragonHold3.BallCntOver > 0), "46 reflects occupancy"
        Assert closed(3) = (DragonHold4.BallCntOver > 0), "47 reflects occupancy"
        Assert closed(4) = (sw48.BallCntOver > 0), "48 reflects occupancy"
        Assert ids(0) = 44 And ids(4) = 48, "only Dragon contacts change"
        Writes = Writes + 1
        ' Deliberately does NOT acknowledge to the ROM. The test controls that.
    End Sub
End Class
Function GetBalls()
    Dim balls()
    ReDim balls(TestLiveBalls - 1)
    GetBalls = balls
End Function
Sub Assert(condition, message)
    If Not condition Then
        WScript.Echo "FAIL: " & message
        WScript.Quit 1
    End If
End Sub
Sub ResetFixture()
    Set Controller = New TestController
    Controller.Ready = 1 : Controller.Count = 3 : Controller.Flags = 9
    Controller.Target = 2 : Controller.Accounted = 3 : Controller.Complete = 1 : Controller.TaskId = 0
    Controller.Unavailable = False : Controller.Writes = 0
    Controller.Coil1 = 0 : Controller.Coil2 = 0
    Controller.TroughCount = 5 : Controller.TroughFlags = 0
    Controller.PlungerCount = 0 : Controller.PlungerFlags = 0
    Set Plunger = New TestPlunger
    Set Debug = New DebugSink
    Set sw15 = New TestCatcher : Set sw16 = New TestCatcher
    Set sw17 = New TestCatcher : Set sw18 = New TestCatcher
    Set sw19 = New TestCatcher : Set sw20 = New TestCatcher
    Set sw48 = New TestCatcher
    Set DragonHold1 = New TestCatcher : Set DragonHold2 = New TestCatcher
    Set DragonHold3 = New TestCatcher : Set DragonHold4 = New TestCatcher
    TestLiveBalls = 1 : TestNextId = 1 ' one captive ball remains throughout
    Set DNDInstalledBalls(0) = sw20.CreateBall
    Set DNDInstalledBalls(1) = sw19.CreateBall
    Set DNDInstalledBalls(2) = sw18.CreateBall
    Set DNDInstalledBalls(3) = sw17.CreateBall
    Set DNDInstalledBalls(4) = sw16.CreateBall
    Set DNDInstalledBalls(5) = DragonHold1.CreateBall
    Set DNDInstalledBalls(6) = DragonHold2.CreateBall
    Set DNDInstalledBalls(7) = DragonHold3.CreateBall
    GameTime = 0 : TestFailure = ""
    DNDDragonEjectPending = False : DNDDragonExitReady = False
    DNDHoldPendingTo = 0 : DNDTroughPendingTo = 0
    DNDStartupInit
End Sub
Sub Tick(atTime)
    GameTime = atTime
    DNDStartupTick
End Sub
Sub Settle()
    Dim start
    start = GameTime
    Tick start + 500 : Tick start + 1000 : Tick start + 1500
End Sub


' Args: recovery module, callback example (or extracted complete table script).
Dim sourceFiles, sourceStream, recoverySource, callbackSource, sourcePattern, sourceMatches, callbackName
If WScript.Arguments.Count <> 2 Then
    WScript.Echo "Usage: cscript //nologo DndStartupScriptTest.vbs recovery.vbs callbacks.vbs"
    WScript.Quit 2
End If
Set sourceFiles = CreateObject("Scripting.FileSystemObject")
Set sourceStream = sourceFiles.OpenTextFile(WScript.Arguments(0), 1)
recoverySource = sourceStream.ReadAll
sourceStream.Close
Set sourcePattern = New RegExp
sourcePattern.MultiLine = True
sourcePattern.Pattern = "^Sub DNDStartupReportFailure\b[\s\S]*?^End Sub"
Set sourceMatches = sourcePattern.Execute(recoverySource)
If sourceMatches.Count <> 1 Then WScript.Quit 2
' Only presentation is mocked; execute the actual recovery state machine.
recoverySource = sourcePattern.Replace(recoverySource, "Sub DNDStartupReportFailure(ByVal reason)" & vbCrLf & "TestFailure = reason" & vbCrLf & "End Sub")
ExecuteGlobal recoverySource
Set sourceStream = sourceFiles.OpenTextFile(WScript.Arguments(1), 1)
callbackSource = sourceStream.ReadAll
sourceStream.Close
For Each callbackName In Array("DNDSolTrough", "DNDSolAutoPlunger")
    sourcePattern.Pattern = "^Sub " & callbackName & "\b[\s\S]*?^End Sub"
    Set sourceMatches = sourcePattern.Execute(callbackSource)
    If sourceMatches.Count <> 1 Then WScript.Quit 2
    ExecuteGlobal sourceMatches(0).Value
Next


ResetFixture
Controller.Ready = 0 : Controller.Count = 0 : Controller.Flags = 0
Settle
Assert DNDStartupState = 0 And TestLiveBalls = 9, "preboot BSS zero is not healthy"
Controller.Ready = 1 : Controller.Count = 3 : Controller.Flags = 9
Controller.TaskId = &H32 : Settle
Assert DNDStartupState = 0 And Controller.Writes = 0, "boot task prevents unload"
Controller.TaskId = &H3A : Settle
Assert DNDStartupState = 0, "current Dragon manager prevents unload"
Controller.TaskId = 0 : Controller.Complete = 0 : Settle
Assert DNDStartupState = 0, "partial queue does not establish idle"
Controller.Complete = 1 : Settle
Assert DNDStartupState = 1 And TestLiveBalls = 6, "owned Dragon balls physically removed"
Assert Controller.Writes = 1, "one actual empty contact batch"
Settle
Assert DNDStartupState = 1 And TestLiveBalls = 6, "host input is not guest acknowledgment"
Controller.Count = 0 : Controller.Flags = 8 : Controller.Target = 0
Settle
Assert DNDStartupState = 1, "observed empty without accounting is not acknowledged"
Controller.Accounted = 0
Controller.TaskId = &H3A : Settle
Assert DNDStartupState = 1, "fault cleared inside live task does not allow refill"
Controller.TaskId = &H3D : Settle
Assert DNDStartupState = 2 And TestLiveBalls = 9, "three restored only after empty clear idle"
Assert DragonHold1.Creates = 2 And DragonHold1.Destroys = 1, "exactly one replacement per held ball"
Assert Controller.Writes = 2, "one true filled contact batch"
Controller.Count = 3 : Controller.Flags = 0 : Controller.Target = 0 : Settle
Assert DNDStartupState = 2, "stale target zero is not acknowledged refill"
Controller.Target = 3 : Settle
Assert DNDStartupState = 2, "refill also requires accounted three"
Controller.Accounted = 3 : Controller.TaskId = 0 : Settle
Assert DNDStartupState = 3 And TestLiveBalls = 9, "native accounting unlocks play"
Controller.Flags = 9 : Settle
Assert DNDStartupState = 3 And Controller.Writes = 2, "later gameplay fault never retriggers startup recovery"

ResetFixture
Controller.Flags = 8 : Controller.Target = 0 : Controller.Accounted = 0 : Settle
Assert DNDStartupState = 0, "healthy observation still requires initialized accounting"
Controller.Accounted = 3 : Settle
Assert DNDStartupState = 3 And Controller.Writes = 0, "healthy dormant target needs no intervention"
Assert DragonHold1.Creates = 1 And DragonHold1.Destroys = 0, "healthy ball identities retained"

ResetFixture
Controller.Unavailable = True : Tick 500
Assert DNDStartupState = 4 And TestFailure <> "", "missing getter fails visibly"
Assert TestLiveBalls = 9 And DragonHold1.Destroys = 0, "unavailable diagnostics never unload"

ResetFixture
Controller.Ready = 0 : Tick 120001
Assert DNDStartupState = 4 And TestLiveBalls = 9, "timeout preserves unmodified inventory"

ResetFixture
DNDInstalledBalls(5).ID = 987
Dim replacement : Set replacement = New TestBall : replacement.ID = 123
Set DragonHold1.LastCapturedBall = replacement
Settle
Assert DNDStartupState = 4 And DragonHold1.Destroys = 0, "foreign ball identity is never destroyed"

ResetFixture
DNDHoldPendingTo = 1 : Settle
Assert DNDStartupState = 4 And Controller.Writes = 0, "in-flight transfer blocks recovery"

ResetFixture
DragonHold2.RefuseRemoval = True : Settle
Assert DNDStartupState = 4 And TestLiveBalls = 8, "partial removal fails without creating replacements"
Assert DragonHold3.Destroys = 0 And DNDStartupRemoved = 1, "partial failure stops further removal"
Assert Not (DNDInstalledBalls(6) Is Nothing), "unremoved ball reference remains owned"

ResetFixture
Settle
Controller.Count = 0 : Controller.Accounted = 0 : Controller.Flags = 8 : Controller.Target = 0
DragonHold2.FailCreate = True : Settle
Assert DNDStartupState = 4 And TestLiveBalls = 7, "COM failure during refill stops at the real partial inventory"
Assert DragonHold1.Creates = 2 And DragonHold2.Creates = 1 And DragonHold3.Creates = 1, "failed refill is not repeated"
Settle
Assert TestLiveBalls = 7, "failed startup never silently manufactures replacements"

ResetFixture
Controller.Ready = 0
Dim i
For i = 1 To 100 : DNDStartupTick : Next
Assert DNDStartupState = 0 And Controller.Writes = 0, "paused GameTime cannot advance startup"

ResetFixture
Settle
Assert DNDStartupState = 1, "fixture is in genuine empty acknowledgment"
DNDSolTrough True : DNDSolAutoPlunger True
Assert sw20.Kicks = 0 And Plunger.Fires = 0, "native loader requests cannot move retained trough balls"
Assert DNDStartupInventory(0) And TestLiveBalls = 6, "real retained inventory survives loader commands"
Controller.Count = 0 : Controller.Accounted = 0 : Controller.Flags = 8 : Controller.Target = 0
Controller.TaskId = &H3D : Settle
Assert DNDStartupState = 2, "waiting loader does not prevent refill"
Controller.Count = 3 : Controller.Accounted = 3 : Controller.Flags = 0 : Controller.Target = 3
Settle
Assert DNDStartupState = 2, "loader must terminate before launches are released"
Controller.TaskId = &H36 : Settle
Assert DNDStartupState = 2, "pending trough manager blocks launch release"
Controller.TaskId = &H37 : Settle
Assert DNDStartupState = 2, "pending autoplunge manager blocks launch release"
Controller.TaskId = 0 : Controller.Coil1 = 1 : Settle
Assert DNDStartupState = 2, "energized launch output is not idle"
Controller.Coil1 = 0 : Controller.TroughFlags = &H10 : Settle
Assert DNDStartupState = 2, "native trough pending state must settle"
Controller.TroughFlags = 0 : Controller.PlungerCount = 1 : Settle
Assert DNDStartupState = 2, "unexpected shooter occupancy prevents false ready"
Controller.PlungerCount = 0
DNDSolTrough True : Tick GameTime + 500
Assert DNDStartupState = 2, "late queued loader callback restarts quiet window"
Settle
Assert DNDStartupState = 3 And sw20.Kicks = 0 And Plunger.Fires = 0, "completion does not replay held outputs"
DNDSolTrough False : DNDSolAutoPlunger False
Assert sw20.Kicks = 0 And Plunger.Fires = 0, "off edges never launch balls"
DNDSolTrough True : DNDSolAutoPlunger True
Assert sw20.Kicks = 1 And Plunger.Fires = 1, "fresh normal gameplay coil callbacks work after completion"
Assert TestLiveBalls = 9, "normal launch preserves total physical balls"

ResetFixture
Controller.Flags = 8 : Controller.TaskId = &H3D : Controller.PlungerFlags = &H10 : Settle
Assert DNDStartupState = 3 And Controller.Writes = 0, "intact healthy bypass permits dormant loader and plunger state without staging"

ResetFixture
Controller.Flags = 8 : DNDTroughPendingTo = 20 : Settle
Assert DNDStartupState = 4 And Controller.Writes = 0, "healthy bypass cannot ignore an in-flight table transfer"

ResetFixture
Controller.Flags = 8
Set replacement = New TestBall : replacement.ID = 555
Set sw20.LastCapturedBall = replacement
Settle
Assert DNDStartupState = 4 And InStr(TestFailure, "sw20") > 0, "healthy foreign trough ball fails with exact predicate"

ResetFixture
DNDStartupState = 4
DNDSolTrough True : DNDSolAutoPlunger True
Assert sw20.Kicks = 0 And Plunger.Fires = 0, "failed startup retains physical launch interlock until reload"

ResetFixture
Settle
Controller.Count = 0 : Controller.Accounted = 0 : Controller.Flags = 8 : Controller.Target = 0 : Settle
Controller.Count = 3 : Controller.Accounted = 3 : Controller.Flags = 0 : Controller.Target = 3
Tick GameTime + 500 : Tick GameTime + 500
Assert DNDStartupState = 2 And DNDStartupStableSince >= 0, "final gate is nearly settled"
DNDSolTrough True
Assert DNDStartupStableSince = -1, "late held ON edge resets the complete final stable window"
Tick GameTime + 1500
Assert DNDStartupState = 2, "a long frame cannot reuse pre-edge stable samples"
Settle
Assert DNDStartupState = 3 And sw20.Kicks = 0, "settled handoff never replays held edge"
DNDSolTrough True
Assert sw20.Kicks = 1, "next fresh gameplay pulse is never swallowed"

WScript.Echo "PASS: installed startup regressions plus native loader coil hold, native completion, quiet queue, and normal fresh serve"
