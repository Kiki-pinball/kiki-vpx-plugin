' D&D LE 1.10.0: recover a saved Dragon Lock fault only during table startup.
' Requires the read-only Controller diagnostic getters and verified D&D profile.
' All switch writes describe actual kicker/trigger occupancy. No audit resets.
Const DNDStartupTimeoutMs = 120000
Const DNDStartupPollMs = 500
Const DNDStartupStableMs = 1000
Dim DNDStartupState, DNDStartupSince, DNDStartupNext, DNDStartupStableSince
Dim DNDStartupRemoved, DNDStartupOriginalBallCount, DNDStartupLastLaunchRequest
Dim DNDStartupInventoryReason

Sub DNDStartupInit()
    DNDStartupState = 0
    DNDStartupSince = GameTime
    DNDStartupNext = GameTime
    DNDStartupStableSince = -1
    DNDStartupRemoved = 0
    DNDStartupLastLaunchRequest = GameTime - DNDStartupStableMs
    DNDStartupOriginalBallCount = DNDStartupBallCount()
    Debug.Print "D&D startup: waiting for native ball-device initialization"
End Sub

' The native attract loader may request a trough serve while the Dragon is
' deliberately empty. Hold only physical launch actions during initialization;
' keep every switch truthful and never replay a held request after completion.
Function DNDStartupHoldLaunch(ByVal coilId)
    DNDStartupHoldLaunch = (DNDStartupState <> 3)
    If Not DNDStartupHoldLaunch Then Exit Function
    DNDStartupLastLaunchRequest = GameTime
    DNDStartupStableSince = -1
    Debug.Print "D&D startup: holding launch coil " & coilId & " in phase " & DNDStartupState
End Function

Function DNDStartupBallCount()
    Dim balls
    balls = GetBalls
    DNDStartupBallCount = UBound(balls) + 1
End Function

Function DNDStartupOwnsBall(ByRef ball, ByRef catcher)
    DNDStartupOwnsBall = False
    If Not IsObject(ball) Then Exit Function
    If ball Is Nothing Then Exit Function
    If catcher.BallCntOver <> 1 Then Exit Function
    Dim captured
    Set captured = catcher.LastCapturedBall
    If captured Is Nothing Then Exit Function
    DNDStartupOwnsBall = (captured.ID = ball.ID)
End Function

Function DNDStartupInventory(ByVal dragonCount)
    DNDStartupInventory = False
    DNDStartupInventoryReason = ""
    If DNDDragonEjectPending Or DNDDragonExitReady Then DNDStartupInventoryReason = "Dragon VUK transfer is in flight" : Exit Function
    If DNDHoldPendingTo <> 0 Or DNDTroughPendingTo <> 0 Then DNDStartupInventoryReason = "a Dragon or main-trough transfer is reserved" : Exit Function
    If sw15.BallCntOver <> 0 Or DragonHold4.BallCntOver <> 0 Or sw48.BallCntOver <> 0 Then DNDStartupInventoryReason = "trough entrance, Dragon entrance, or stack sensor is occupied" : Exit Function
    If Not DNDStartupOwnsBall(DNDInstalledBalls(0), sw20) Then DNDStartupInventoryReason = "sw20 no longer holds its original startup ball" : Exit Function
    If Not DNDStartupOwnsBall(DNDInstalledBalls(1), sw19) Then DNDStartupInventoryReason = "sw19 no longer holds its original startup ball" : Exit Function
    If Not DNDStartupOwnsBall(DNDInstalledBalls(2), sw18) Then DNDStartupInventoryReason = "sw18 no longer holds its original startup ball" : Exit Function
    If Not DNDStartupOwnsBall(DNDInstalledBalls(3), sw17) Then DNDStartupInventoryReason = "sw17 no longer holds its original startup ball" : Exit Function
    If Not DNDStartupOwnsBall(DNDInstalledBalls(4), sw16) Then DNDStartupInventoryReason = "sw16 no longer holds its original startup ball" : Exit Function
    Dim actualCount
    actualCount = DNDStartupBallCount()
    If actualCount <> DNDStartupOriginalBallCount - 3 + dragonCount Then
        DNDStartupInventoryReason = "physical ball total " & actualCount & ", expected " & (DNDStartupOriginalBallCount - 3 + dragonCount)
        Exit Function
    End If
    If dragonCount = 3 Then
        If Not DNDStartupOwnsBall(DNDInstalledBalls(5), DragonHold1) Then DNDStartupInventoryReason = "DragonHold1 no longer holds its original startup ball" : Exit Function
        If Not DNDStartupOwnsBall(DNDInstalledBalls(6), DragonHold2) Then DNDStartupInventoryReason = "DragonHold2 no longer holds its original startup ball" : Exit Function
        If Not DNDStartupOwnsBall(DNDInstalledBalls(7), DragonHold3) Then DNDStartupInventoryReason = "DragonHold3 no longer holds its original startup ball" : Exit Function
    ElseIf dragonCount = 0 Then
        If DragonHold1.BallCntOver <> 0 Or DragonHold2.BallCntOver <> 0 Or DragonHold3.BallCntOver <> 0 Then DNDStartupInventoryReason = "the Dragon holds are not empty" : Exit Function
    Else
        Exit Function
    End If
    DNDStartupInventory = True
End Function

Sub DNDStartupSyncDragon()
    Controller.SetSwitchBatch Array(44, 45, 46, 47, 48), Array( _
        DragonHold1.BallCntOver > 0, DragonHold2.BallCntOver > 0, _
        DragonHold3.BallCntOver > 0, DragonHold4.BallCntOver > 0, sw48.BallCntOver > 0)
End Sub

' Each getter reports its own validity. A readable device record alone can be
' uninitialized BSS; the ready probe and complete native task walk are required.
Function DNDStartupSnapshot(ByRef ballCount, ByRef flags, ByRef target, ByRef accounted)
    Dim probe, devices, queue, row, found, taskId, releaseLaunch
    Dim troughReady, plungerReady
    DNDStartupSnapshot = False
    probe = Controller.GetProfileProbe("ball_devices_ready")
    If probe(0) <> 1 Or probe(1) <> 0 Or probe(2) <> 1 Or probe(3) <> 1 Then Exit Function
    If probe(4) <> 1 Or probe(5) <> 1 Or probe(6) <> 1 Or probe(7) <> 1 Then Exit Function
    probe = Controller.GetProfileProbe("dragon_lock_accounted")
    If probe(0) <> 1 Or probe(1) <> 0 Or probe(2) <> 1 Or probe(3) <> 1 Then Exit Function
    If probe(4) <> 1 Or probe(5) <> 1 Or probe(6) <> 1 Then Exit Function
    accounted = probe(7)
    devices = Controller.GetStartDiagnostics()
    If devices(0, 0) <> 1 Or devices(0, 1) <> 0 Or devices(0, 2) <> 1 Or devices(0, 3) <> 1 Then Exit Function
    If (devices(0, 4) And 8) = 0 Then Exit Function
    found = False
    troughReady = False
    plungerReady = False
    For row = 1 To UBound(devices, 1)
        If devices(row, 0) = 1 And devices(row, 2) = 1 Then
            troughReady = (devices(row, 1) = 5 And (devices(row, 3) And &H11) = 0)
        End If
        If devices(row, 0) = 2 And devices(row, 2) = 1 Then
            plungerReady = (devices(row, 1) = 0 And (devices(row, 3) And &H11) = 0)
        End If
        If devices(row, 0) = 5 Then
            If devices(row, 2) <> 1 Then Exit Function
            ballCount = devices(row, 1)
            flags = devices(row, 3)
            target = devices(row, 5)
            found = True
        End If
    Next
    If Not found Then Exit Function
    releaseLaunch = (DNDStartupState = 2)
    If releaseLaunch Then
        If Not troughReady Or Not plungerReady Then Exit Function
    End If
    queue = Controller.GetEventQueueDiagnostics()
    If queue(0, 0) <> 1 Or queue(0, 1) <> 0 Or queue(0, 2) <> 1 Or queue(0, 3) <> 1 Then Exit Function
    If queue(0, 9) <> 1 Then Exit Function
    For row = 1 To UBound(queue, 1)
        taskId = queue(row, 0)
        If taskId = &H32 Or taskId = &H3A Then Exit Function
        If releaseLaunch Then
            If taskId = &H36 Or taskId = &H37 Or taskId = &H3D Then Exit Function
        End If
        ' The title's task &H3D waits for a loader event during attract. It is
        ' allowed while empty, but must finish before enabling normal launches.
    Next
    If (flags And &H10) <> 0 Then Exit Function
    If releaseLaunch Then
        If Controller.Solenoid(1) <> 0 Or Controller.Solenoid(2) <> 0 Then Exit Function
        If GameTime - DNDStartupLastLaunchRequest < DNDStartupStableMs Then Exit Function
    End If
    DNDStartupSnapshot = True
End Function

Sub DNDStartupFail(ByVal reason)
    DNDStartupState = 4
    Debug.Print "D&D startup recovery stopped: " & reason
    DNDStartupReportFailure reason
End Sub

Sub DNDStartupReportFailure(ByVal reason)
    MsgBox "D&D startup recovery stopped: " & reason & vbCrLf & _
        "Start is blocked. Close and reload the table after correcting the problem. " & _
        "Tech Alerts and saved audits have not been reset.", vbExclamation, "D&D startup"
End Sub

Sub DNDStartupAdvance(ByVal nextState)
    DNDStartupState = nextState
    DNDStartupSince = GameTime
    DNDStartupStableSince = -1
End Sub

Function DNDStartupRemoveBall(ByVal index, ByRef catcher)
    DNDStartupRemoveBall = False
    If catcher.DestroyBall() <> 1 Then Exit Function
    Set DNDInstalledBalls(index) = Nothing
    DNDStartupRemoved = DNDStartupRemoved + 1
    DNDStartupRemoveBall = True
End Function

Sub DNDStartupTick()
    If DNDStartupState >= 3 Then Exit Sub
    Dim message
    On Error Resume Next
    DNDStartupTickCore
    If Err.Number <> 0 Then
        message = Err.Description
        Err.Clear
        ' Report whatever physical state a partial operation actually left.
        DNDStartupSyncDragon
        Err.Clear
        On Error GoTo 0
        DNDStartupFail "a startup operation failed: " & message
        Exit Sub
    End If
    On Error GoTo 0
End Sub

Sub DNDStartupTickCore()
    If GameTime < DNDStartupNext Then Exit Sub
    DNDStartupNext = GameTime + DNDStartupPollMs
    If GameTime - DNDStartupSince > DNDStartupTimeoutMs Then
        DNDStartupFail "the ROM did not acknowledge the expected ball state. Check that the matching Kiki plugin/runtime is installed."
        Exit Sub
    End If
    Dim count, flags, target, accounted, valid
    valid = DNDStartupSnapshot(count, flags, target, accounted)
    If Not valid Then
        DNDStartupStableSince = -1
        Exit Sub
    End If
    Select Case DNDStartupState
        Case 0
            If count <> 3 Or accounted <> 3 Then
                DNDStartupStableSince = -1
                Exit Sub
            End If
        Case 1
            If count <> 0 Or accounted <> 0 Or (flags And 1) <> 0 Then
                DNDStartupStableSince = -1
                Exit Sub
            End If
        Case 2
            If count <> 3 Or accounted <> 3 Or (flags And 1) <> 0 Or target <> 3 Then
                DNDStartupStableSince = -1
                Exit Sub
            End If
    End Select
    If DNDStartupStableSince < 0 Then DNDStartupStableSince = GameTime
    If GameTime - DNDStartupStableSince < DNDStartupStableMs Then Exit Sub
    Select Case DNDStartupState
        Case 0
            If Not DNDStartupInventory(3) Then
                DNDStartupFail "the startup ball inventory changed: " & DNDStartupInventoryReason
                Exit Sub
            End If
            If (flags And 1) = 0 Then
                DNDStartupAdvance 3
                Debug.Print "D&D startup: Dragon healthy; no recovery needed"
                Exit Sub
            End If
            ' Startup only: remove the three owned initialization balls. DestroyBall
            ' changes native occupancy; resubmit that measured state as one batch.
            If Not DNDStartupRemoveBall(5, DragonHold1) Then
                DNDStartupSyncDragon
                DNDStartupFail "Dragon Hold 1 could not release its startup ball."
                Exit Sub
            End If
            If Not DNDStartupRemoveBall(6, DragonHold2) Then
                DNDStartupSyncDragon
                DNDStartupFail "Dragon Hold 2 could not release its startup ball."
                Exit Sub
            End If
            If Not DNDStartupRemoveBall(7, DragonHold3) Then
                DNDStartupSyncDragon
                DNDStartupFail "Dragon Hold 3 could not release its startup ball."
                Exit Sub
            End If
            DNDStartupSyncDragon
            If Not DNDStartupInventory(0) Then
                DNDStartupFail "the physical Dragon did not become empty. " & DNDStartupInventoryReason
                Exit Sub
            End If
            DNDStartupAdvance 1
            Debug.Print "D&D startup: Dragon emptied; waiting for native fault clearance"
        Case 1
            If DNDStartupRemoved <> 3 Or Not DNDStartupInventory(0) Then
                DNDStartupFail "the empty startup inventory changed. " & DNDStartupInventoryReason
                Exit Sub
            End If
            Set DNDInstalledBalls(5) = DragonHold1.CreateBall
            Set DNDInstalledBalls(6) = DragonHold2.CreateBall
            Set DNDInstalledBalls(7) = DragonHold3.CreateBall
            DNDStartupRemoved = 0
            DNDStartupSyncDragon
            If Not DNDStartupInventory(3) Then
                DNDStartupFail "the three Dragon balls were not restored correctly. " & DNDStartupInventoryReason
                Exit Sub
            End If
            DNDStartupAdvance 2
            Debug.Print "D&D startup: three Dragon balls restored; waiting for native accounting"
        Case 2
            If Not DNDStartupInventory(3) Then
                DNDStartupFail "the restored startup balls moved before acknowledgment. " & DNDStartupInventoryReason
                Exit Sub
            End If
            DNDStartupAdvance 3
            Debug.Print "D&D startup: saved Dragon fault recovered; eight installed balls ready"
    End Select
End Sub
