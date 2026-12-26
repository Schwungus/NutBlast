extends Node2D


func _ready() -> void: 
	NutBlast.init("NutBlast Godot Test")
	
	multiplayer.peer_connected.connect(_on_player_connected)
	multiplayer.peer_disconnected.connect(_on_player_disconnected)
	
	var peer = NutBlastPeer.new()
	peer.idgaf(8, false) # TODO: put 16 players here once the server-side off-by-one fix is pushed
	multiplayer.multiplayer_peer = peer


func _on_player_connected(id: int) -> void:
	print("hi ", id)


func _on_player_disconnected(id: int) -> void:
	print("bye ", id)


func _process(_delta: float) -> void:
	pass
