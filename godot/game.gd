extends Node2D


func _ready() -> void: 
	NutBlast.init("NutBlast Godot Test", 1)
	
	var peer = NutBlastPeer.new()
	peer.idgaf(16, false)
	multiplayer.multiplayer_peer = peer


func _process(delta: float) -> void:
	pass
