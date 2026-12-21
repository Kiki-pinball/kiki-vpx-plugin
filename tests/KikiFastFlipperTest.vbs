Option Explicit
Dim fileSystem, loaderSource, classStart, classEnd
Set fileSystem = CreateObject("Scripting.FileSystemObject")
loaderSource = fileSystem.OpenTextFile(WScript.Arguments(0), 1).ReadAll
classStart = InStr(loaderSource, "Class KikiFastFlipper")
classEnd = InStr(classStart, loaderSource, "End Class")
ExecuteGlobal Mid(loaderSource, classStart, classEnd - classStart + Len("End Class"))
Dim Controller, GameTime, physicsEvents, switchReleaseCount, flipperAdapter
Dim rightPhysicsEvents, secondFlipperAdapter
GameTime = 0 : physicsEvents = "" : switchReleaseCount = 0
Class FakeController
    Public Running, FastFlippersRequested, RulePermission
    Public FastFlippersAvailable, CapabilityDeclarations
    Public Sub ConfigureFastFlippers(available)
        FastFlippersAvailable = available
        CapabilityDeclarations = CapabilityDeclarations + 1
    End Sub
    Public Function GetSwitchRule(switchId, driverId)
        Require (switchId = 9 And driverId = 3) Or (switchId = 10 And driverId = 4), "registered mapping"
        GetSwitchRule = RulePermission
    End Function
End Class
Class OldController
    Public Running
End Class
Sub Require(condition, message)
    If Not condition Then WScript.Echo "FAIL: " & message : WScript.Quit 1
End Sub
Sub Physics(enabled)
    physicsEvents = physicsEvents & CInt(enabled) & ";"
End Sub
Sub RightPhysics(enabled)
    rightPhysicsEvents = rightPhysicsEvents & CInt(enabled) & ";"
End Sub
Sub KikiSw(switchId, closed)
    Require (switchId = 9 Or switchId = 10) And Not closed, "reset releases only its held input"
    switchReleaseCount = switchReleaseCount + 1
End Sub
Set Controller = New FakeController
Controller.Running = True : Controller.FastFlippersRequested = True : Controller.RulePermission = 1
Set flipperAdapter = New KikiFastFlipper
flipperAdapter.Init 9, 3, "Physics"
Require Controller.FastFlippersAvailable And Controller.CapabilityDeclarations = 1, "adapter initialization declares table support"
flipperAdapter.Key True
Require physicsEvents = "-1;" And flipperAdapter.Active, "press runs physics without coil acknowledgement"
flipperAdapter.Key True : flipperAdapter.Coil True : flipperAdapter.Coil True
Require physicsEvents = "-1;", "autorepeat and acknowledgements cannot duplicate physics or sound"
flipperAdapter.Key False : flipperAdapter.Coil True
Require physicsEvents = "-1;0;", "release is immediate and delayed on cannot raise flipper"
flipperAdapter.Key True
Controller.RulePermission = 0 : flipperAdapter.Update
Require physicsEvents = "-1;0;-1;0;", "permission loss drops a held flipper immediately"
flipperAdapter.Coil False : flipperAdapter.Coil True
Require physicsEvents = "-1;0;-1;0;", "disarm suppresses delayed coil edges even after an off acknowledgement"
Controller.RulePermission = 2 : flipperAdapter.Update
Require physicsEvents = "-1;0;-1;0;-1;", "explicit native/service ownership still drives coils"
flipperAdapter.Reset
Require switchReleaseCount = 1, "reset releases outstanding player switch"
Require Controller.FastFlippersAvailable, "motion reset does not remove table support"
Controller.RulePermission = -1 : GameTime = 1000
flipperAdapter.Coil False : flipperAdapter.Key True
Require Not flipperAdapter.Active, "unsupported runtime uses normal outputs"
flipperAdapter.Coil True
Require Right(physicsEvents, 3) = "-1;", "unsupported runtime still dispatches coil"
Controller.FastFlippersRequested = False : Controller.RulePermission = 1
flipperAdapter.Coil False : flipperAdapter.Key True
Require Not flipperAdapter.Active And Right(physicsEvents, 2) = "0;", "off bypasses immediate path"
Controller.FastFlippersRequested = True : flipperAdapter.Update
Require flipperAdapter.Active, "enabled preference uses qualified rule"
Controller.RulePermission = -1 : GameTime = 1020 : flipperAdapter.Update
Require flipperAdapter.Active, "transient busy observation has bounded grace"
GameTime = 1100 : flipperAdapter.Update
Require Not flipperAdapter.Active, "stale permission expires"
Controller.Running = False : flipperAdapter.Update
Require Not flipperAdapter.Active And Right(physicsEvents, 2) = "0;", "stop releases local motion"
Controller.Running = True : Controller.RulePermission = 1
flipperAdapter.Update
Require Right(physicsEvents, 2) = "0;", "restart requires fresh input before raising the flipper"
flipperAdapter.Key True : flipperAdapter.Key False
Controller.RulePermission = 2 : flipperAdapter.Coil True
Require Not flipperAdapter.Active And Right(physicsEvents, 3) = "-1;", "explicit CPU drive takes ownership after immediate release"
flipperAdapter.Coil False
Set Controller = New OldController : Controller.Running = True
flipperAdapter.Init 9, 3, "Physics"
flipperAdapter.Coil True
Require Not flipperAdapter.Active And Right(physicsEvents, 3) = "-1;", "old controller falls back"

flipperAdapter.Reset
Set Controller = New FakeController
Controller.Running = True
Controller.FastFlippersRequested = True
Controller.RulePermission = 1
physicsEvents = ""
rightPhysicsEvents = ""
flipperAdapter.Init 9, 3, "Physics"
Set secondFlipperAdapter = New KikiFastFlipper
secondFlipperAdapter.Init 10, 4, "RightPhysics"
Require Controller.FastFlippersAvailable And Controller.CapabilityDeclarations = 2, "both adapters may declare support"
flipperAdapter.Key True
secondFlipperAdapter.Key True
Require physicsEvents = "-1;" And rightPhysicsEvents = "-1;", "simultaneous holds actuate both registered flippers"
flipperAdapter.Key False
secondFlipperAdapter.Update
Require physicsEvents = "-1;0;" And rightPhysicsEvents = "-1;", "one release cannot disturb the other held flipper"
secondFlipperAdapter.Reset
Require rightPhysicsEvents = "-1;0;", "reset releases the remaining held flipper"
WScript.Echo "PASS: immediate input, release, reconciliation, disarm, reset and fallback"
