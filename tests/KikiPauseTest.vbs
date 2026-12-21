Option Explicit
Dim files, stream, source, expression, matches
Set files = CreateObject("Scripting.FileSystemObject")
Set stream = files.OpenTextFile(WScript.Arguments(0), 1)
source = stream.ReadAll : stream.Close
Set expression = New RegExp
expression.MultiLine = True
expression.Pattern = "^Sub KikiInit\b[\s\S]*?^End Sub"
Set matches = expression.Execute(source)
If matches.Count <> 1 Then WScript.Quit 2
ExecuteGlobal matches(0).Value

Dim Controller, UseLamps, UseModSol, MotorCallback, table, writes, lastPause, customCalls
UseModSol = 2 : writes = 0 : customCalls = 0
Class FakeController
    Public Property Let Pause(value)
        writes = writes + 1 : lastPause = value
    End Property
End Class
Class FakeTable
    Public Name
End Class
Sub vpmInit(aTable)
    UseModSol = 0
End Sub
Sub KikiTick
End Sub
Sub KikiExit
End Sub
Sub Custom_Paused
    customCalls = customCalls + 1 : Controller.Pause = True
End Sub
Sub Custom_UnPaused
    customCalls = customCalls + 1 : Controller.Pause = False
End Sub
Sub Require(condition, message)
    If Not condition Then WScript.Echo "FAIL: " & message : WScript.Quit 1
End Sub
Set Controller = New FakeController
Set table = New FakeTable
table.Name = "Default"
KikiInit table
Execute "Default_Paused"
Require writes = 1 And lastPause = True, "default pause reaches controller"
Execute "Default_UnPaused"
Require writes = 2 And lastPause = False, "default resume reaches controller"
Require UseModSol = 2, "initialization retains modulated coils"
KikiInit table
Execute "Default_Paused"
Require writes = 3 And lastPause = True, "reinitialization preserves working handler"
table.Name = "Custom"
KikiInit table
Custom_Paused : Custom_UnPaused
Require customCalls = 2 And writes = 5 And lastPause = False, "custom pause handlers retain their work"
WScript.Echo "Pause and resume callbacks passed"
