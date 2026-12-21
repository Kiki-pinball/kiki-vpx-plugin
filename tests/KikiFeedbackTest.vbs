Option Explicit
Dim source, files, stream, expression, matches, name, body
Set files = CreateObject("Scripting.FileSystemObject")
Set stream = files.OpenTextFile(WScript.Arguments(0), 1)
source = stream.ReadAll
stream.Close
Set expression = New RegExp
expression.MultiLine = True
For Each name In Array("LoadKiki", "KikiOpenBackglass", "KikiWarn", "KikiWarnB2SName", "KikiStartBackglass", "KikiDOF", "KikiDOFState")
    expression.Pattern = "^(Sub|Function) " & name & "\b[\s\S]*?^End (Sub|Function)"
    Set matches = expression.Execute(source)
    If matches.Count <> 1 Then WScript.Quit 2
    ' Exercise the real loader with a fake COM factory; never start an installed B2S server.
    body = Replace(matches(0).Value, "CreateObject(""B2S.Server"")", "MakeBackglass()")
    ExecuteGlobal body
Next

Const DOFOff = 0, DOFOn = 1, DOFPulse = 2
Dim KikiController, B2SController, B2ScGameName, KikiProfileId, KikiGameName
Dim events, warnings, created, runs, factoryFails, runFails, resolved
events = "" : warnings = 0 : created = 0 : runs = 0
factoryFails = False : runFails = False : resolved = False

Class FakeController
    Public Sub DOF(number, value)
        events = events & number & ":" & value & ";"
    End Sub
    Public Sub LogWarning(message)
        warnings = warnings + 1
    End Sub
End Class

Class FakeBackglass
    Public Sub Run()
        runs = runs + 1
        If runFails Then Err.Raise 5
    End Sub
End Class

Function MakeBackglass()
    created = created + 1
    If factoryFails Then Err.Raise 429
    Set MakeBackglass = New FakeBackglass
End Function

Sub LoadCore
End Sub
Sub KikiSetSystemHelp
End Sub
Sub KikiResolveCabinet
    resolved = True
End Sub
Sub KikiCreateController(showErrors)
    Set KikiController = New FakeController
End Sub
Sub KikiDebug(message)
End Sub
Sub Require(condition, message)
    If Not condition Then
        WScript.Echo "FAIL: " & message
        WScript.Quit 1
    End If
End Sub

LoadKiki "TEST_LE/1.2.3"
Require KikiGameName = "test_le-1.2.3", "retain the versioned game identity"
Require resolved And created = 1 And runs = 1, "LoadKiki opens the backglass automatically without B2ScGameName"
Require warnings = 0, "no warning for an absent legacy name"
KikiOpenBackglass
Require created = 1 And runs = 1, "do not create or run a second backglass"
B2ScGameName = "legacy"
KikiWarnB2SName
KikiStartBackglass
Require warnings = 2, "legacy name and explicit startup warn without failing"
Require created = 1 And runs = 1, "deprecated startup does not open another server"

KikiDOF 101, DOFOn
KikiDOF 101, DOFOff
KikiDOF 107, DOFPulse
KikiDOF 108, KikiDOFState(True)
Require events = "101:1;101:0;107:1;107:0;108:1;", "direct script events preserve pulse edges and order"
Set B2SController = Nothing
events = ""
KikiDOF 109, DOFOn
Require events = "109:1;", "DOF works without a backglass server"
factoryFails = True
KikiOpenBackglass
Require B2SController Is Nothing, "failed COM creation leaves no stale server"
Require Err.Number = 0, "missing B2S is optional"
factoryFails = False
KikiOpenBackglass
Require created = 3 And runs = 2, "retry after failed creation can start a server"
Set B2SController = Nothing
runFails = True
KikiOpenBackglass
Require Err.Number = 0, "a backglass run failure does not abort the table script"
Set KikiController = Nothing
KikiDOF 110, DOFPulse
Require Err.Number = 0, "missing Kiki controller is an optional no-op"
WScript.Echo "PASS: automatic backglass, legacy calls, optional server and direct DOF events"
