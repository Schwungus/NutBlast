extends Node2D


@onready var player_spawner := $PlayerSpawner
@onready var players_root := $Players


func _ready() -> void:
	NutBlast.init("NutBlast Godot Test")

	multiplayer.peer_connected.connect(_on_player_connected)
	multiplayer.peer_disconnected.connect(_on_player_disconnected)

	player_spawner.spawn_function = _build_player

	var peer := NutBlastPeer.new()
	peer.p2p_ready.connect(_on_p2p_ready)
	peer.idgaf(16)
	multiplayer.multiplayer_peer = peer


func _on_p2p_ready() -> void:
	print("ready to p2p!!!")

	if NutBlast.is_master():
		_do_spawn(1)
	else:
		_request_my_spawn.rpc_id(1)


func _do_spawn(peer_id: int) -> void:
	if NutBlast.is_master() and not _player_exists(peer_id):
		player_spawner.spawn(peer_id)


@rpc("any_peer", "call_remote", "reliable")
func _request_my_spawn() -> void:
	_do_spawn(multiplayer.get_remote_sender_id())


func _player_exists(id: int) -> bool:
	return players_root.has_node(str(id))


func _build_player(id: int) -> Player:
	var node := preload("res://player.tscn").instantiate()
	node.set_multiplayer_authority(id)
	node.name = str(id)
	return node


func _on_player_connected(id: int) -> void:
	print("hi, ", id, "!")


func _on_player_disconnected(id: int) -> void:
	print("bye, ", id, "!")

	if not NutBlast.is_master():
		return

	var node := players_root.get_node_or_null(str(id))

	if node:
		node.queue_free()
