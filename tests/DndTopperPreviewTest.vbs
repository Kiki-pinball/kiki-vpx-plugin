Option Explicit
Const LeftFlipperKey = 42, RightFlipperKey = 54, LeftTiltKey = 29, RightTiltKey = 157
Const CenterTiltKey = 57, PlungerKey = 28, StartGameKey = 2, LeftMagnaSave = 30, RightMagnaSave = 40
Dim Controller, source, mode, reservedAction
reservedAction = 0
Function VPXActionKey(action)
	VPXActionKey = 100 + action
	If action = 10 And reservedAction <> 0 Then VPXActionKey = reservedAction
End Function
Class PreviewController
	Public State, Writes
	Private Sub Class_Initialize()
		Writes = 0
	End Sub
	Public Property Get TopperPreviewState()
		TopperPreviewState = State
	End Property
	Public Property Let TopperPreviewState(value)
		State = value : Writes = Writes + 1
	End Property
End Class
Sub Check(condition, message)
	If Not condition Then WScript.Echo "FAIL: " & message : WScript.Quit 1
End Sub
Set Controller = New PreviewController
source = CreateObject("Scripting.FileSystemObject").OpenTextFile(WScript.Arguments(0)).ReadAll
mode = WScript.Arguments(1)
If mode <> "disabled" Then source = Replace(source, "DNDTopperManualEnabled = False", "DNDTopperManualEnabled = True")
If mode = "remapped" Then source = Replace(source, "DNDTopperNextKey = 27", "DNDTopperNextKey = 36")
If mode = "collision" Then
	source = Replace(source, "DNDTopperPreviousKey = 26", "DNDTopperPreviousKey = 42")
	reservedAction = 27
End If
If mode = "unbound" Then source = Replace(source, "DNDTopperNextKey = 27", "DNDTopperNextKey = 0")
ExecuteGlobal source
DNDInitTopperPreview
Check Controller.State = -1, "starts automatic"
If mode = "disabled" Then
	Check Not DNDTopperManualEnabled, "debugging defaults off"
	Check Not DNDTopperPreviewKey(27, True), "disabled down passes through"
	Check Not DNDTopperPreviewKey(27, False), "disabled up passes through"
	Check Not DNDTopperPreviewKey(26, True), "disabled previous passes through"
	Check Controller.Writes = 1, "disabled sends no preview changes"
ElseIf mode = "collision" Then
	Check Not DNDTopperPreviewKey(42, True), "flipper binding preserved"
	Check Not DNDTopperPreviewKey(27, True), "configured action preserved"
ElseIf mode = "unbound" Then
	Check Not DNDTopperPreviewKey(0, True), "zero is unassigned"
	Check Not DNDTopperPreviewKey(27, True), "removed binding passes through"
Else
	Dim nextKey, expected, writes, modifier
	nextKey = 27
	If mode = "remapped" Then
		nextKey = 36
		Check Not DNDTopperPreviewKey(27, True), "old binding passes through"
	End If
	For Each expected In Array(0, 1, 2, -1, 0)
		writes = Controller.Writes
		Check DNDTopperPreviewKey(nextKey, True) And Controller.State = expected, "next cycles through automatic and three states"
		Check DNDTopperPreviewKey(nextKey, True) And Controller.Writes = writes + 1, "repeat does not cycle"
		Check DNDTopperPreviewKey(nextKey, False) And Controller.State = expected, "release remains latched"
	Next
	For Each expected In Array(-1, 2, 1, 0, -1)
		Check DNDTopperPreviewKey(26, True) And Controller.State = expected, "previous cycles backwards with wrap"
		Check DNDTopperPreviewKey(26, False), "previous release consumed"
	Next
	For Each modifier In Array(29, 157, 42, 54, 56, 184)
		writes = Controller.Writes
		Check Not DNDTopperPreviewKey(modifier, True), "modifier reaches table controls"
		Check Not DNDTopperPreviewKey(nextKey, True), "modified shortcut passes through"
		Check Not DNDTopperPreviewKey(nextKey, False), "modified shortcut release passes through"
		Check Not DNDTopperPreviewKey(modifier, False), "modifier release reaches table controls"
		Check Controller.Writes = writes, "modified shortcut never changes preview"
	Next
	For Each expected In Array(2, 20, 21, 22, 23, 24, 32)
		Check Not DNDTopperPreviewKey(expected, True), "game controls and old preview keys pass through"
	Next
End If
WScript.Echo "PASS topper preview: " & mode
