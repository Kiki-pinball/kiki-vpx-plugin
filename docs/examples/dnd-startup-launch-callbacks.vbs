Sub DNDSolTrough(ByVal enabled)
    If Not enabled Then Exit Sub
    If DNDStartupHoldLaunch(1) Then Exit Sub
    KikiDOF 107, DOFPulse
    If sw20.BallCntOver > 0 Then sw20.Kick 68, 20
End Sub

Sub DNDSolAutoPlunger(ByVal enabled)
    If Not enabled Then Exit Sub
    If DNDStartupHoldLaunch(2) Then Exit Sub
    KikiDOF 108, DOFPulse
    ' A full-stroke ROM launch, without a virtual ball factory.
    Plunger.AutoPlunger = True
    Plunger.Fire
    Plunger.AutoPlunger = False
End Sub
