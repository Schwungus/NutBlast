extends Node2D


@onready var players := $Players


func _ready() -> void:
	NutBlast.init("NutBlast Godot Test")

	multiplayer.peer_connected.connect(_on_player_connected)
	multiplayer.peer_disconnected.connect(_on_player_disconnected)

	var peer := NutBlastPeer.new()
	peer.idgaf(16, false)
	multiplayer.multiplayer_peer = peer


func _on_player_connected(id: int) -> void:
	print("hi, ", id, "!")

	var node := preload("res://player.tscn").instantiate()
	node.set_multiplayer_authority(id)
	node.name = str(id)
	players.add_child(node, true)


func _on_player_disconnected(id: int) -> void:
	print("bye, ", id, "!")

	var node := players.get_node_or_null(str(id))

	if node:
		node.queue_free()
