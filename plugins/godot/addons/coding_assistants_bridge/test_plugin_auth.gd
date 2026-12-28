extends SceneTree

## Headless check: missing or wrong plugin tokens are refused. The token is never printed.

const PluginAuth := preload("plugin_auth.gd")


func _init() -> void:
	var failed := 0
	var token := PluginAuth.load_or_create_token()
	if token.length() < 32:
		push_error("token file was not created")
		failed += 1
	if PluginAuth.authorize_request({"op": "get_scene_summary", "args": {}}) == "":
		push_error("missing token was accepted")
		failed += 1
	if PluginAuth.authorize_request({"op": "get_scene_summary", "args": {}, "token": "00"}) == "":
		push_error("wrong token was accepted")
		failed += 1
	if PluginAuth.authorize_request({"op": "get_scene_summary", "args": {}, "token": token}) != "":
		push_error("matching token was refused")
		failed += 1
	if failed == 0:
		print("godot plugin auth: ok")
		quit(0)
	else:
		quit(1)
