Option Explicit
Dim files, stream, source, expression, matches, name
Set files = CreateObject("Scripting.FileSystemObject")
Set stream = files.OpenTextFile(WScript.Arguments(0), 1)
source = stream.ReadAll : stream.Close
Set expression = New RegExp : expression.MultiLine = True
For Each name In Array("KikiAddCoil", "KikiDispatchCoils", "KikiDispatchSystemSignals", "KikiTick")
    expression.Pattern = "^(Sub|Function) " & name & "\b[\s\S]*?^End (Sub|Function)"
    Set matches = expression.Execute(source)
    If matches.Count <> 1 Then WScript.Quit 2
    ExecuteGlobal matches(0).Value
Next
Dim KikiCoilNums(), KikiCoilRefs(), KikiCoilCount, Controller, events, received, reads
Dim KikiEosCount, KikiHiSolCount, KikiVpmTickLast, GameTime, vpmTimer
Dim KikiEosFlippers(), KikiEosClosed(), KikiEosSwitches()
Dim KikiHiSolNums(), KikiHiSolLast(), KikiHiSolRefs()
Dim KikiSystemSignalCount, KikiSystemSignalRefs
KikiSystemSignalCount = 0
Const KikiVpmTickMs = 40
KikiCoilCount = 0 : received = "" : reads = 0
KikiEosCount = 0 : KikiHiSolCount = 0 : GameTime = 0 : KikiVpmTickLast = 0
Class FakeController
    Public CoilEventsEnabled
    Public Property Get CoilEvents
        reads = reads + 1
        CoilEvents = events
        events = Empty
    End Property
End Class
Class OldController
End Class
Sub Require(ok, message)
    If Not ok Then WScript.Echo "FAIL: " & message : WScript.Quit 1
End Sub
Sub Capture(level, duration, resync)
    received = received & level & ":" & duration & ":" & resync & ";"
End Sub
Sub WrongCallback(level, duration, resync)
    Require False, "replaced callback must not run"
End Sub
Set Controller = New OldController
KikiTick
Require reads = 0, "unmodified tables never access new properties"
Set Controller = New FakeController
KikiAddCoil 5, "WrongCallback"
KikiAddCoil 5, "Capture"
KikiAddCoil 511, "Capture"
Require KikiCoilCount = 2 And Controller.CoilEventsEnabled, "replacement avoids double dispatch and registration opts in"
Dim batch(4, 3), i
For i = 0 To 4
    batch(i, 0) = 5 : batch(i, 1) = 200 : batch(i, 2) = 15 : batch(i, 3) = 0
Next
batch(0, 1) = 255 : batch(0, 2) = 19
batch(3, 0) = 511 : batch(3, 1) = 0 : batch(3, 2) = 0 : batch(3, 3) = 1
batch(4, 0) = 77
events = batch
KikiTick
Require reads = 1, "one drain per tick for all callbacks"
Require received = "255:19:False;200:15:False;200:15:False;0:0:True;", "duration, repeats, high ID and resync forwarded exactly"
KikiTick
Require reads = 2 And received = "255:19:False;200:15:False;200:15:False;0:0:True;", "Empty is safe and does not repeat callbacks"
events = Array()
KikiTick
Require reads = 3, "zero-row array also drains safely"
On Error Resume Next
KikiAddCoil 512, "Capture"
Require Err.Number <> 0, "out of range driver rejected"
Err.Clear
KikiAddCoil 7, "MissingCallback"
Require Err.Number <> 0, "missing callback fails at registration"
Err.Clear
On Error Goto 0
Require KikiCoilCount = 2, "failed registrations leave subscriptions intact"
WScript.Echo "PASS: optional coil callbacks, exact dispatch, replacement and legacy compatibility"
