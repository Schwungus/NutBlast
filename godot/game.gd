extends Node2D


func _ready() -> void: 
	NutBlast.init("NutBlast Godot Test", 1)
	
	var peer = NutBlastPeer.new()
	peer.idgaf(8, false) # TODO: put 16 players here once the server-side off-by-one fix is pushed
	multiplayer.multiplayer_peer = peer


func _process(_delta: float) -> void:
	pass
