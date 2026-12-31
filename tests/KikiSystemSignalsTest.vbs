Option Explicit
Dim source, files, stream, expression, matches, name
Set files = CreateObject("Scripting.FileSystemObject")
Set stream = files.OpenTextFile(WScript.Arguments(0), 1)
source = stream.ReadAll : stream.Close
Set expression = New RegExp : expression.MultiLine = True
For Each name In Array("KikiSystemSignalKey", "KikiAddSystemSignal", "KikiDispatchSystemSignals", "KikiTick")
    expression.Pattern = "^(Sub|Function) " & name & "\b[\s\S]*?^End (Sub|Function)"
    Set matches = expression.Execute(source)
    If matches.Count <> 1 Then WScript.Quit 2
    ExecuteGlobal matches(0).Value
Next
Dim KikiSystemSignalRefs, KikiSystemSignalCount, Controller, events, received, reads
Dim capturedRow
Dim KikiEosCount, KikiHiSolCount, KikiVpmTickLast, GameTime, vpmTimer
Dim KikiEosFlippers(), KikiEosClosed(), KikiEosSwitches()
Dim KikiHiSolNums(), KikiHiSolLast(), KikiHiSolRefs()
Const KikiVpmTickMs = 40
KikiSystemSignalCount = 0 : received = "" : reads = 0
KikiEosCount = 0 : KikiHiSolCount = 0 : GameTime = 0 : KikiVpmTickLast = 0
Class FakeController
    Public Property Get SystemSignals
        reads = reads + 1
        SystemSignals = events
        events = Empty
    End Property
End Class
Class OldController
End Class
Sub KikiDispatchCoils
End Sub
Sub Require(ok, message)
    If Not ok Then WScript.Echo "FAIL: " & message : WScript.Quit 1
End Sub
Sub Capture(kind, controllerId, number, flags, value, speed, acceleration, deceleration, timestampUs)
    capturedRow = Array(kind, controllerId, number, flags, value, speed, acceleration, deceleration, timestampUs)
    received = received & kind & ":" & controllerId & ":" & number & ":" & flags & ":" & value & ":" & _
        speed & ":" & acceleration & ":" & deceleration & ":" & timestampUs & ";"
End Sub
Sub WrongCallback(kind, controllerId, number, flags, value, speed, acceleration, deceleration, timestampUs)
    Require False, "replaced or unrelated callback ran"
End Sub
Sub FailCallback(kind, controllerId, number, flags, value, speed, acceleration, deceleration, timestampUs)
    Err.Raise 5, "test callback", "physics callback failure"
End Sub
Set Controller = New OldController
KikiTick
Require reads = 0, "legacy tables never access native properties"
KikiAddSystemSignal 1, 0, 5, "WrongCallback"
KikiAddSystemSignal 1, 0, 5, "Capture"
KikiAddSystemSignal 1, 1, 5, "WrongCallback"
KikiAddSystemSignal 2, 0, 5, "WrongCallback"
KikiAddSystemSignal 2, 2113, 0, "Capture"
KikiAddSystemSignal 3, 65538, 0, "Capture"
KikiAddSystemSignal 4, 65538, 0, "Capture"
KikiAddSystemSignal 5, 65536, 0, "Capture"
KikiAddSystemSignal 6, 65539, 0, "Capture"
Require KikiSystemSignalCount = 8, "kind/controller/device identity and replacement"
Set Controller = New FakeController
Dim batch(8, 8), row, col
For row = 0 To 8
    For col = 0 To 8 : batch(row, col) = 0 : Next
Next
batch(0, 0) = 1 : batch(0, 2) = 5 : batch(0, 4) = 255 : batch(0, 8) = 1000000
batch(1, 0) = 1 : batch(1, 2) = 5 : batch(1, 4) = 255 : batch(1, 8) = 1001000
batch(2, 0) = 1 : batch(2, 2) = 5 : batch(2, 8) = 1019000
batch(3, 0) = 2 : batch(3, 1) = 2113 : batch(3, 4) = 16711935 : batch(3, 8) = 999000
batch(4, 0) = 3 : batch(4, 1) = 65538 : batch(4, 3) = 1 : batch(4, 4) = 90.25 : batch(4, 8) = 1020000
batch(5, 0) = 4 : batch(5, 1) = 65538 : batch(5, 4) = 1 : batch(5, 8) = 1020001
batch(6, 0) = 5 : batch(6, 1) = 65536 : batch(6, 4) = 12.5 : batch(6, 8) = 1020002
batch(7, 0) = 6 : batch(7, 1) = 65539 : batch(7, 3) = 7 : batch(7, 4) = -15.5
batch(7, 5) = 10 : batch(7, 6) = 20 : batch(7, 7) = 30 : batch(7, 8) = 1020003
batch(8, 0) = 1 : batch(8, 2) = 77 ' unbound device
events = batch
KikiTick
Require reads = 1, "one drain per tick for every bound device"
Dim expected
expected = "1:0:5:0:255:0:0:0:1000000;1:0:5:0:255:0:0:0:1001000;1:0:5:0:0:0:0:0:1019000;" & _
    "2:2113:0:0:16711935:0:0:0:999000;3:65538:0:1:90.25:0:0:0:1020000;" & _
    "4:65538:0:0:1:0:0:0:1020001;5:65536:0:0:12.5:0:0:0:1020002;" & _
    "6:65539:0:7:-15.5:10:20:30:1020003;"
Require received = expected, "all kinds, units, flags, repeated levels and per-controller event times preserved"
KikiTick
Require reads = 2 And received = expected, "empty queue never repeats physical outputs"
events = Array()
KikiTick
Require reads = 3 And received = expected, "zero-row array is safe"
Dim invalid
For Each invalid In Array(-1, 0.5, 4294967296.0, "invalid")
    On Error Resume Next
    KikiAddSystemSignal 1, invalid, 0, "Capture"
    Require Err.Number <> 0, "invalid controller address rejected"
    Err.Clear
    KikiAddSystemSignal 1, 0, invalid, "Capture"
    Require Err.Number <> 0, "invalid device address rejected"
    Err.Clear
    On Error Goto 0
Next
On Error Resume Next
KikiAddSystemSignal 7, 0, 0, "Capture"
Require Err.Number <> 0, "unknown kind rejected"
Err.Clear
KikiAddSystemSignal 1, 0, 5, "MissingCallback"
Require Err.Number <> 0, "missing callback fails before replacing existing binding"
Err.Clear
On Error Goto 0
Require KikiSystemSignalCount = 8, "failed registration preserves existing bindings"
received = "" : events = batch
KikiTick
Require received = expected, "failed replacement leaves original handlers usable"
KikiAddSystemSignal 1, 4294967295.0, 4294967295.0, "Capture"
Require KikiSystemSignalCount = 9, "unsigned addresses do not overflow signed VBScript Long"
Dim wide(0, 8)
For col = 0 To 8 : wide(0, col) = 0 : Next
wide(0, 0) = 1 : wide(0, 1) = 4294967295.0 : wide(0, 2) = 4294967295.0
wide(0, 8) = 9007199254740991.0
events = wide
KikiTick
Require capturedRow(1) = 4294967295.0 And capturedRow(2) = 4294967295.0 And _
    capturedRow(8) = 9007199254740991.0, "unsigned addresses and exact double timestamp reach callback"
' An unpowered axis record must still reach its table handler at shutdown.
wide(0, 0) = 6 : wide(0, 1) = 65539 : wide(0, 2) = 0 : wide(0, 3) = 4
wide(0, 4) = -15.5 : wide(0, 8) = 1020004
events = wide
KikiTick
Require capturedRow(0) = 6 And capturedRow(3) = 4 And capturedRow(4) = -15.5, "axis power-off preserves target and units"
' Neighboring wide keys must never alias a packed address.
KikiAddSystemSignal 2, 127, 16383, "Capture"
KikiAddSystemSignal 2, 128, 0, "WrongCallback"
KikiAddSystemSignal 2, 126, 32767, "WrongCallback"
wide(0, 0) = 2.0 : wide(0, 1) = 127.0 : wide(0, 2) = 16383.0
events = wide
KikiTick
Require capturedRow(1) = 127 And capturedRow(2) = 16383, "packed address boundary"
KikiAddSystemSignal 1, 0, 5, "FailCallback"
events = batch
On Error Resume Next
KikiTick
Require Err.Number = 5 And Err.Source = "test callback", "table callback errors remain visible"
Err.Clear
On Error Goto 0
WScript.Echo "PASS: native output binding, exact dispatch, timing, replacement and legacy compatibility"
