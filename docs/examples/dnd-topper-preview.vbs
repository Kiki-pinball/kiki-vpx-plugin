' Paste into the table script. Call DNDInitTopperPreview after controller startup.
' First line of KeyDown: If DNDTopperPreviewKey(keycode, True) Then Exit Sub
' First line of KeyUp:   If DNDTopperPreviewKey(keycode, False) Then Exit Sub
' Opt-in debugging only. DirectInput scan codes; 0 leaves a binding unassigned.
Const DNDTopperManualEnabled = False
Const DNDTopperPreviousKey = 26 ' [ : previous state
Const DNDTopperNextKey = 27     ' ] : next state

Dim DNDTopperPreviewKeys, DNDTopperPreviewHeld(1)
Dim DNDTopperModifierKeys, DNDTopperModifierHeld(5)

Sub DNDInitTopperPreview()
	Dim binding, other, action, reserved
	DNDTopperPreviewKeys = Array(DNDTopperPreviousKey, DNDTopperNextKey)
	DNDTopperModifierKeys = Array(29, 157, 42, 54, 56, 184) ' Left/right Ctrl, Shift, Alt
	For binding = 0 To 5
		DNDTopperModifierHeld(binding) = False
	Next
	reserved = Array(LeftFlipperKey, RightFlipperKey, LeftTiltKey, RightTiltKey, CenterTiltKey, _
		PlungerKey, StartGameKey, LeftMagnaSave, RightMagnaSave, 1, 20, 24, 25, 32, _
		29, 157, 42, 54, 56, 184, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 87, 88)
	For binding = 0 To 1
		DNDTopperPreviewHeld(binding) = False
		For Each other In reserved
			If DNDTopperPreviewKeys(binding) = other Then DNDTopperPreviewKeys(binding) = 0
		Next
		' Respect configured VPX actions; table-specific bindings still need review.
		For action = 0 To 32
			If DNDTopperPreviewKeys(binding) = VPXActionKey(action) Then DNDTopperPreviewKeys(binding) = 0
		Next
		For other = 0 To binding - 1
			If DNDTopperPreviewKeys(binding) = DNDTopperPreviewKeys(other) Then DNDTopperPreviewKeys(binding) = 0
		Next
	Next
	Controller.TopperPreviewState = -1
End Sub

Function DNDTopperPreviewKey(ByVal keycode, ByVal pressed)
	Dim binding, modifier, state
	DNDTopperPreviewKey = False
	If Not DNDTopperManualEnabled Or keycode = 0 Then Exit Function
	If Not IsArray(DNDTopperPreviewKeys) Then Exit Function
	For modifier = 0 To 5
		If keycode = DNDTopperModifierKeys(modifier) Then
			DNDTopperModifierHeld(modifier) = pressed
			Exit Function
		End If
	Next
	For binding = 0 To 1
		If keycode = DNDTopperPreviewKeys(binding) Then
			If pressed Then
				For modifier = 0 To 5
					If DNDTopperModifierHeld(modifier) Then Exit Function
				Next
				DNDTopperPreviewKey = True
				If Not DNDTopperPreviewHeld(binding) Then
					state = Controller.TopperPreviewState
					If state < -1 Or state > 2 Then state = -1
					If binding = 0 Then
						state = state - 1
						If state < -1 Then state = 2
					Else
						state = state + 1
						If state > 2 Then state = -1
					End If
					Controller.TopperPreviewState = state
				End If
			Else
				DNDTopperPreviewKey = DNDTopperPreviewHeld(binding)
			End If
			DNDTopperPreviewHeld(binding) = pressed
			Exit Function
		End If
	Next
End Function
