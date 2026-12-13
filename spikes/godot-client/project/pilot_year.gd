extends Node


func _ready() -> void:
	var pilot := ApsisPilot.new()
	if not pilot.start_pilot():
		get_tree().quit(1)
		return
	print("godot digest ", pilot.run_pilot_year())
	get_tree().quit()
