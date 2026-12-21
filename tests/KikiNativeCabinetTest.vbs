Option Explicit
Dim source, files, stream, expression, matches, name
Set files = CreateObject("Scripting.FileSystemObject")
Set stream = files.OpenTextFile(WScript.Arguments(0), 1)
source = stream.ReadAll : stream.Close
Set expression = New RegExp : expression.MultiLine = True
For Each name In Array("KikiStartGame", "KikiRestartGame", "KikiExit", "KikiCabinetId", "KikiResolveCabinet")
    expression.Pattern = "^(Sub|Function) " & name & "\b[\s\S]*?^End (Sub|Function)"
    Set matches = expression.Execute(source)
    If matches.Count <> 1 Then WScript.Quit 2
    ExecuteGlobal matches(0).Value
Next
Dim Controller, KikiController, KikiConnected, KikiProfileId, KikiGameName, vpmTimer
Dim swStartButton, swTournament, swTilt, swSlamTilt, swCoin1, swCoin2, swCoin3, swCoin4
Dim swEnter, swUp, swDown, swCancel, swLLFlip, swLRFlip, swULFlip, swURFlip, swLockbar
Dim starts, lookups, resetCount, failStart
Dim shutdownDispatches : shutdownDispatches = 0
starts = 0 : lookups = 0 : resetCount = 0 : failStart = False
Class FakeController
    Public Running
    Public Sub Run
        starts = starts + 1
        If failStart Then Err.Raise 5
        Running = True
    End Sub
    Public Sub [Stop]
        Running = False
    End Sub
    Public Function CabinetSwitch(role)
        lookups = lookups + 1 : CabinetSwitch = ""
        If Not Running Then Exit Function
        Select Case role
            Case "start" : CabinetSwitch = "14"
            Case "flipper_left" : CabinetSwitch = "8"
            Case "service_plus" : CabinetSwitch = "7"
            Case "service_back" : CabinetSwitch = "C9"
        End Select
    End Function
End Class
Class FakeTimer
    Public Sub Reset
        resetCount = resetCount + 1
    End Sub
End Class
Sub KikiCreateController(showErrors)
    WScript.Quit 3
End Sub
Sub BeginModal
End Sub
Sub EndModal
End Sub
Function KikiSw(number, closed)
    KikiSw = True
End Function
Sub KikiDispatchSystemSignals
    Require Not Controller.Running, "power-off callbacks run after Stop and before Run"
    shutdownDispatches = shutdownDispatches + 1
End Sub
Sub Require(condition, message)
    If Not condition Then
        WScript.Echo "FAIL: " & message
        WScript.Quit 1
    End If
End Sub
Set Controller = New FakeController : Controller.Running = False
Set KikiController = Controller : Set vpmTimer = New FakeTimer
KikiResolveCabinet
Require IsEmpty(swStartButton), "unverified package has no cabinet map"
swLLFlip = 77 : swLockbar = "" ' table overrides, including intentionally unbound
KikiStartGame False
Require Controller.Running And KikiConnected, "successful native startup"
Require swStartButton = 14 And swUp = 7 And swCancel = "C9", "roles resolve after Run with numeric/string IDs"
Require swLLFlip = 77 And swLockbar = "", "startup preserves explicit bindings"
Require IsEmpty(swTournament), "missing role stays unbound"
KikiStartGame False
Require starts = 1 And swLLFlip = 77, "idempotent start preserves overrides"
swUp = Empty
KikiRestartGame
Require starts = 2 And resetCount = 1 And swUp = 7 And swLLFlip = 77, "restart resolves missing roles without replacing overrides"
Require shutdownDispatches = 1, "shared restart delivers final native power-off records"
Controller.Stop : failStart = True : swStartButton = Empty
Dim before : before = lookups
KikiStartGame False
Require Not Controller.Running And IsEmpty(swStartButton) And lookups = before, "failed start never discovers a cabinet map"
KikiExit
Require shutdownDispatches = 2, "shared exit delivers native power-off records after stopping"
WScript.Echo "PASS: deferred native cabinet discovery, restart, overrides, missing roles and failed startup"
