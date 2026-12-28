extends RefCounted

## Shared token for the Godot bridge TCP server.
##
## Loopback bind is not authentication. The plugin and the MCP client share
## `<CA_HOME>/plugin.token` (mode 0600). The token is never printed.

const TOKEN_FILE := "plugin.token"
const TOKEN_ERROR := "plugin token missing or wrong"
const TOKEN_UNAVAILABLE := "plugin token unavailable"


static func ca_home() -> String:
	var ca_home_env := OS.get_environment("CA_HOME").strip_edges()
	if ca_home_env != "":
		return ca_home_env
	var raw := OS.get_environment("ROGUE_PLAY_DATA").strip_edges()
	var rp_root := raw if raw != "" else OS.get_environment("HOME").path_join("RoguePlay-Data")
	if raw.begins_with("~/"):
		rp_root = OS.get_environment("HOME").path_join(raw.substr(2))
	return rp_root.path_join("ca")


static func token_path() -> String:
	return ca_home().path_join(TOKEN_FILE)


static func is_token(token: String) -> bool:
	if token.length() < 32:
		return false
	for i in token.length():
		var c := token.unicode_at(i)
		var hex := (c >= 48 and c <= 57) or (c >= 97 and c <= 102) or (c >= 65 and c <= 70)
		if not hex:
			return false
	return true


static func tokens_match(presented: String, expected: String) -> bool:
	var left := presented.to_utf8_buffer()
	var right := expected.to_utf8_buffer()
	if left.size() != right.size():
		return false
	var diff := 0
	for i in left.size():
		diff |= left[i] ^ right[i]
	return diff == 0


static func _chmod_private(path: String) -> void:
	OS.execute("chmod", PackedStringArray(["600", path]), [], false, false)


static func _write_token(path: String, token: String) -> void:
	var file := FileAccess.open(path, FileAccess.WRITE)
	if file == null:
		push_error("[coding-assistants] could not write the plugin token file")
		return
	file.store_string(token)
	file.close()
	_chmod_private(path)


static func load_or_create_token() -> String:
	var dir := ca_home()
	DirAccess.make_dir_recursive_absolute(dir)
	var path := token_path()
	if FileAccess.file_exists(path):
		var existing := FileAccess.get_file_as_string(path).strip_edges()
		if is_token(existing):
			_chmod_private(path)
			return existing
	var token := ""
	var crypto := Crypto.new()
	token = crypto.generate_random_bytes(32).hex_encode()
	_write_token(path, token)
	return token


static func authorize_request(message: Variant) -> String:
	if typeof(message) != TYPE_DICTIONARY:
		return TOKEN_ERROR
	var expected := load_or_create_token()
	if expected == "":
		return TOKEN_UNAVAILABLE
	var presented = message.get("token", "")
	if typeof(presented) != TYPE_STRING or presented == "":
		return TOKEN_ERROR
	if tokens_match(presented, expected):
		return ""
	return TOKEN_ERROR
