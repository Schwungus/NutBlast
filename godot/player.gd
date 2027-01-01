class_name Player
extends Node2D


const SPEED := 500.0


func _ready() -> void:
	set_process(is_multiplayer_authority())

	if is_multiplayer_authority():
		$Camera2D.make_current()


func _process(delta: float) -> void:
	var dir := Vector2.ZERO

	dir.x += Input.get_axis("move_left", "move_right")
	dir.y += Input.get_axis("move_up", "move_down")
	dir = dir.normalized()

	translate(dir * SPEED * delta)
