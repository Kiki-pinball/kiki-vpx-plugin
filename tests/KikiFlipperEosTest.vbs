Option Explicit
Dim source, files, stream, expression, matches, name
Set files = CreateObject("Scripting.FileSystemObject")
Set stream = files.OpenTextFile(WScript.Arguments(0), 1)
source = stream.ReadAll
stream.Close
Set expression = New RegExp
expression.MultiLine = True
For Each name In Array("KikiTick", "KikiAddFlipperEos", "KikiFlipperAtEnd")
    expression.Pattern = "^(Sub|Function) " & name & "\b[\s\S]*?^End (Sub|Function)"
    Set matches = expression.Execute(source)
    If matches.Count <> 1 Then WScript.Quit 2
    ExecuteGlobal matches(0).Value
Next

Dim KikiEosFlippers(), KikiEosSwitches(), KikiEosClosed(), KikiEosCount
Dim KikiHiSolCount, KikiHiSolNums(), KikiHiSolLast(), KikiHiSolRefs(), Controller
Dim KikiVpmTickLast, GameTime, vpmTimer, received, calls
Const KikiVpmTickMs = 40
KikiEosCount = 0 : KikiHiSolCount = 0 : GameTime = 0 : KikiVpmTickLast = 0
Set received = CreateObject("Scripting.Dictionary")
calls = 0

Class TestFlipper
    Public CurrentAngle, EndAngle
End Class

Sub KikiDispatchCoils
End Sub

Sub KikiDispatchSystemSignals
End Sub

Sub KikiSw(number, closed)
    received(number) = closed
    calls = calls + 1
End Sub

Sub Require(condition, message)
    If Not condition Then
        WScript.Echo "FAIL: " & message
        WScript.Quit 1
    End If
End Sub

Dim left, right
Set left = New TestFlipper : left.CurrentAngle = 120 : left.EndAngle = 70
Set right = New TestFlipper : right.CurrentAngle = -70 : right.EndAngle = -70
KikiAddFlipperEos left, 11
KikiAddFlipperEos right, 12
KikiTick
Require received(11) = True, "resting contact must close"
Require received(12) = False, "registration at end of stroke must report open"
Require calls = 2, "first poll must publish both physical states"
KikiTick
Require calls = 2, "unchanged position must not duplicate edges"
left.CurrentAngle = 71.5
right.CurrentAngle = -120
KikiTick
Require received(11) = False, "end-of-stroke contact must open"
Require received(12) = True, "returned flipper must close contact"
left.CurrentAngle = 90
KikiTick
Require received(11) = True, "falling flipper must restore its contact"
Require calls = 5, "one edge per physical transition"
WScript.Echo "PASS: normally closed EOS registration, travel, hold and return"
