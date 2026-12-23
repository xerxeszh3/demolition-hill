# SPDX-License-Identifier: GPL-3.0-or-later
# Main menu and lobby: play offline with bots, host a game (optionally
# opening the port with UPnP), join by address or from the LAN list, and
# wait in the lobby until the host starts the round.
#
# Headless/test flags (after `--`): --host, --join=ADDRESS, --port=N,
# --name=NAME, --bots=N, --seed=N, --track=dirt|paved|snow, --autostart=PLAYERS (host starts once that many are
# in), --offline. --net-lag/--net-loss are read by Net.
extends Control

const DISCOVERY_PORT := 27016
const DISCOVERY_MAGIC := "DEMOHILL1"
const MAX_LAN_ENTRIES := 16
const ADDRESS_REFRESH_SECONDS := 2.0

var _name_edit: LineEdit
var _paint_button: ColorPickerButton
var _style_option: OptionButton
var _number_spin: SpinBox
var _bots_spin: SpinBox
var _track_option: OptionButton
var _port_spin: SpinBox
var _address_edit: LineEdit
var _upnp_check: CheckBox
var _status: Label
var _lan_list: ItemList
var _lobby: VBoxContainer
var _roster_label: Label
var _lobby_options: HBoxContainer
var _lobby_bots: SpinBox
var _lobby_track: OptionButton
var _address_panel: VBoxContainer
var _shown_addresses: Array[Dictionary] = []
var _address_timer := 0.0
var _start_button: Button
var _main: VBoxContainer
var _settings_panel: VBoxContainer

var _autostart_players := 0
var _broadcaster: PacketPeerUDP
var _listener: PacketPeerUDP
var _broadcast_timer := 0.0
var _lan_hosts := {}  # "ip:port" -> {"name", "players", "seen"}
var _upnp_thread: Thread


func _ready() -> void:
	_build_ui()
	Net.roster_changed.connect(_refresh_lobby)
	Net.joined_session.connect(_show_lobby)
	Net.join_failed.connect(func(reason): _set_status("Couldn't join: %s" % reason))
	_start_lan_listener()
	if Net.is_online():
		_show_lobby()  # back from a round
	if not Game.notice.is_empty():
		_set_status(Game.notice)
		Game.notice = ""
	_handle_command_line.call_deferred()


func _exit_tree() -> void:
	if _upnp_thread != null and _upnp_thread.is_started():
		_upnp_thread.wait_to_finish()
	if _listener != null:
		_listener.close()
	if _broadcaster != null:
		_broadcaster.close()


func _process(delta: float) -> void:
	_poll_lan()
	if Net.is_host():
		# A VPN can come up after hosting starts.
		_address_timer -= delta
		if _address_timer <= 0.0:
			_address_timer = ADDRESS_REFRESH_SECONDS
			_refresh_addresses()
		_broadcast_timer -= delta
		if _broadcast_timer <= 0.0:
			_broadcast_timer = 1.0
			_broadcast_presence()
		if _autostart_players > 0 and Net.roster.size() >= _autostart_players:
			_autostart_players = 0
			Game.start_network_round()


# --- Actions ------------------------------------------------------------------

func _on_offline() -> void:
	Game.bot_count = int(_bots_spin.value)
	Game.start_offline(Game.bot_count)


func _on_host() -> void:
	Game.bot_count = int(_bots_spin.value)
	var port := int(_port_spin.value)
	var err := Net.host(port, _name_edit.text)
	if err != OK:
		_set_status("Couldn't host on port %d (%s)" % [port, error_string(err)])
		return
	_set_status("Hosting on port %d. Friends need to be on the same network or VPN as you." % port)
	if _upnp_check.button_pressed:
		_upnp_thread = Thread.new()
		_upnp_thread.start(_open_port_with_upnp.bind(port))
	_show_lobby()


func _on_join(address := "") -> void:
	var target := address if not address.is_empty() else _address_edit.text.strip_edges()
	var port := int(_port_spin.value)
	if target.contains(":"):
		port = clampi(int(target.get_slice(":", 1)), 1, 65535)
		target = target.get_slice(":", 0)
	if target.is_empty() or not (target.is_valid_ip_address() or _looks_like_hostname(target)):
		_set_status("Enter the host's IP address or hostname")
		return
	var err := Net.join(target, port, _name_edit.text)
	if err != OK:
		_set_status("Couldn't connect (%s)" % error_string(err))
		return
	if DisplayServer.get_name() != "headless":
		Net.remember_address(JoinAddress.to_type(target, port, Net.DEFAULT_PORT))
	_set_status("Connecting to %s:%d..." % [target, port])


func _on_leave() -> void:
	Net.leave()
	_lobby.visible = false
	_main.visible = true
	_set_status("")


func _open_port_with_upnp(port: int) -> void:
	var upnp := UPNP.new()
	var result := upnp.discover(2000, 2)
	var message := "UPnP: no router found; forward UDP port %d manually" % port
	if result == UPNP.UPNP_RESULT_SUCCESS and upnp.get_gateway() != null and upnp.get_gateway().is_valid_gateway():
		var mapped := upnp.add_port_mapping(port, port, "Demo Hill", "UDP")
		if mapped == UPNP.UPNP_RESULT_SUCCESS:
			message = "UPnP: port %d open. Public address: %s" % [port, upnp.query_external_address()]
	_set_status.call_deferred(message)


# --- LAN discovery ----------------------------------------------------------

func _start_lan_listener() -> void:
	_listener = PacketPeerUDP.new()
	if _listener.bind(DISCOVERY_PORT) != OK:
		_listener = null  # another game on this machine holds the port; LAN list off


func _broadcast_presence() -> void:
	if _broadcaster == null:
		_broadcaster = PacketPeerUDP.new()
		_broadcaster.set_broadcast_enabled(true)
		_broadcaster.set_dest_address("255.255.255.255", DISCOVERY_PORT)
	var message := "%s|%s|%d|%d" % [DISCOVERY_MAGIC, Net.local_name, int(_port_spin.value), Net.roster.size()]
	_broadcaster.put_packet(message.to_utf8_buffer())


func _poll_lan() -> void:
	if _listener == null:
		return
	var now := Time.get_ticks_msec()
	while _listener.get_available_packet_count() > 0:
		var bytes := _listener.get_packet()
		var ip := _listener.get_packet_ip()
		if bytes.size() > 128:
			continue
		var parts := bytes.get_string_from_utf8().split("|")
		if parts.size() != 4 or parts[0] != DISCOVERY_MAGIC:
			continue
		var port := clampi(int(parts[2]), 1, 65535)
		var key := "%s:%d" % [ip, port]
		if not _lan_hosts.has(key) and _lan_hosts.size() >= MAX_LAN_ENTRIES:
			continue
		_lan_hosts[key] = {"name": Net.sanitize_name(parts[1]), "players": clampi(int(parts[3]), 0, 99), "seen": now}
	for key in _lan_hosts.keys():
		if now - int(_lan_hosts[key].seen) > 4000:
			_lan_hosts.erase(key)
	if _lan_list.item_count != _lan_hosts.size():
		_lan_list.clear()
		for key in _lan_hosts:
			var entry: Dictionary = _lan_hosts[key]
			var index := _lan_list.add_item("%s  (%d players)  %s" % [entry.name, entry.players, key])
			_lan_list.set_item_metadata(index, key)


# --- UI -----------------------------------------------------------------------

func _build_ui() -> void:
	var bg := ColorRect.new()
	bg.color = Color(0.11, 0.09, 0.07)
	bg.set_anchors_preset(Control.PRESET_FULL_RECT)
	add_child(bg)
	var center := CenterContainer.new()
	center.set_anchors_preset(Control.PRESET_FULL_RECT)
	add_child(center)
	var column := VBoxContainer.new()
	column.custom_minimum_size = Vector2(560, 0)
	column.add_theme_constant_override("separation", 10)
	center.add_child(column)

	var title := Label.new()
	title.text = "DEMO HILL"
	title.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	title.add_theme_font_size_override("font_size", 64)
	column.add_child(title)
	var subtitle := Label.new()
	subtitle.text = "King of the hill demolition derby"
	subtitle.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	column.add_child(subtitle)
	_build_update_row(column)

	_main = VBoxContainer.new()
	_main.add_theme_constant_override("separation", 8)
	column.add_child(_main)
	_name_edit = _labeled(_main, "Name", LineEdit.new())
	_name_edit.text = Net.local_name
	_name_edit.max_length = Net.MAX_NAME_LENGTH
	_name_edit.text_changed.connect(func(_t): _save_look())
	var car_row := HBoxContainer.new()
	car_row.add_theme_constant_override("separation", 8)
	_paint_button = ColorPickerButton.new()
	_paint_button.color = Net.local_look.paint
	_paint_button.edit_alpha = false
	_paint_button.custom_minimum_size = Vector2(80, 0)
	_paint_button.color_changed.connect(func(_c): _save_look())
	car_row.add_child(_paint_button)
	_style_option = OptionButton.new()
	for style in CarBodyBuilder.STYLE_NAMES.size():
		_style_option.add_item("%s, %d kg" % [CarBodyBuilder.STYLE_NAMES[style], CarSpecs.of(style).mass])
	_style_option.select(Net.local_look.style)
	_style_option.item_selected.connect(func(_i): _save_look())
	car_row.add_child(_style_option)
	var number_label := Label.new()
	number_label.text = "No."
	car_row.add_child(number_label)
	_number_spin = _spin(0, 99, Net.local_look.number)
	_number_spin.value_changed.connect(func(_v): _save_look())
	car_row.add_child(_number_spin)
	_labeled(_main, "Car", car_row)
	_bots_spin = _labeled(_main, "Bots", _spin(0, Game.MAX_BOTS, Game.bot_count))
	_track_option = OptionButton.new()
	for paving_name in OvalTrack.PAVING_NAMES:
		_track_option.add_item(paving_name)
	_track_option.select(Game.paving)
	_track_option.item_selected.connect(func(index): Game.paving = index)
	_labeled(_main, "Track", _track_option)
	_port_spin = _labeled(_main, "Port", _spin(1024, 65535, Net.host_port))
	_address_edit = _labeled(_main, "Host address", LineEdit.new())
	_address_edit.text = Net.last_address()
	_address_edit.placeholder_text = "the address on the host's screen"
	_address_edit.text_submitted.connect(func(_t): _on_join())
	_upnp_check = CheckBox.new()
	_upnp_check.text = "Open the port with UPnP when hosting"
	_main.add_child(_upnp_check)

	var buttons := HBoxContainer.new()
	buttons.add_theme_constant_override("separation", 8)
	_main.add_child(buttons)
	var offline := _button(buttons, "Play offline", _on_offline)
	_button(buttons, "Host game", _on_host)
	_button(buttons, "Join", func(): _on_join())
	_button(buttons, "Settings", func(): _settings_panel.visible = not _settings_panel.visible)
	_button(buttons, "Quit", func(): get_tree().quit())
	_build_settings_panel()
	var lan_title := Label.new()
	lan_title.text = "Games on your network"
	_main.add_child(lan_title)
	_lan_list = ItemList.new()
	_lan_list.custom_minimum_size = Vector2(0, 110)
	_lan_list.item_activated.connect(func(index): _on_join(str(_lan_list.get_item_metadata(index))))
	_main.add_child(_lan_list)

	_lobby = VBoxContainer.new()
	_lobby.visible = false
	_lobby.add_theme_constant_override("separation", 8)
	column.add_child(_lobby)
	_roster_label = Label.new()
	_address_panel = VBoxContainer.new()
	_lobby.add_child(_address_panel)
	_lobby.add_child(_roster_label)
	# The host can change these between rounds without anyone leaving.
	_lobby_options = HBoxContainer.new()
	_lobby_options.add_theme_constant_override("separation", 8)
	_lobby.add_child(_lobby_options)
	_lobby_bots = _labeled(_lobby_options, "Bots", _spin(0, Game.MAX_BOTS, Game.bot_count))
	_lobby_bots.value_changed.connect(func(value):
		Game.bot_count = int(value)
		_refresh_lobby())
	_lobby_track = OptionButton.new()
	for paving_name in OvalTrack.PAVING_NAMES:
		_lobby_track.add_item(paving_name)
	_lobby_track.item_selected.connect(func(index): Game.paving = index)
	_labeled(_lobby_options, "Track", _lobby_track)
	var lobby_buttons := HBoxContainer.new()
	_lobby.add_child(lobby_buttons)
	_start_button = _button(lobby_buttons, "Start round", Game.start_network_round)
	_button(lobby_buttons, "Leave", _on_leave)

	_status = Label.new()
	_status.autowrap_mode = TextServer.AUTOWRAP_WORD
	column.add_child(_status)
	offline.grab_focus.call_deferred()


## The version, and a button to get the next one when there is one.
func _build_update_row(column: VBoxContainer) -> void:
	var row := HBoxContainer.new()
	row.alignment = BoxContainer.ALIGNMENT_CENTER
	row.add_theme_constant_override("separation", 12)
	column.add_child(row)
	var label := Label.new()
	label.text = "Version %s" % Net.version()
	label.modulate.a = 0.7
	row.add_child(label)
	if not Updater.can_update() or Net.is_online():
		return
	var updater := Updater.new()
	add_child(updater)
	var button := _button(row, "Update and restart", updater.download_and_install)
	button.visible = false
	updater.update_found.connect(func(found):
		label.text = "Version %s is out (you have %s)" % [found, Net.version()]
		label.modulate = Color(1.0, 0.8, 0.35)
		button.visible = true)
	updater.up_to_date.connect(func(): label.text = "Version %s (newest)" % Net.version())
	updater.progress.connect(func(fraction):
		button.disabled = true
		label.text = "Downloading: %d%%" % roundi(fraction * 100.0) if fraction < 1.0 else "Installing...")
	updater.failed.connect(func(reason):
		button.disabled = false
		label.text = "Version %s: %s" % [Net.version(), reason])
	updater.check()


func _build_settings_panel() -> void:
	_settings_panel = VBoxContainer.new()
	_settings_panel.visible = false
	_main.add_child(_settings_panel)
	var quality := OptionButton.new()
	for quality_name in Settings.QUALITY_NAMES:
		quality.add_item(quality_name)
	quality.select(Settings.quality)
	_labeled(_settings_panel, "Quality", quality)
	var scale := HSlider.new()
	scale.min_value = 0.5
	scale.max_value = 1.0
	scale.step = 0.05
	scale.value = Settings.render_scale
	_labeled(_settings_panel, "Render scale", scale)
	quality.item_selected.connect(func(index):
		Settings.set_quality(index)
		scale.set_value_no_signal(Settings.render_scale)
		_apply_settings())
	scale.value_changed.connect(func(value):
		Settings.render_scale = value
		_apply_settings())
	for entry in [["Volume", &"master_volume"], ["Your engine", &"engine_volume"], ["Other engines", &"pack_volume"],
			["Crashes and tyres", &"effects_volume"], ["Crowd", &"crowd_volume"]]:
		var volume := HSlider.new()
		volume.max_value = 1.0
		volume.step = 0.05
		volume.value = Settings.get(entry[1])
		volume.value_changed.connect(func(value):
			Settings.set(entry[1], value)
			_apply_settings())
		_labeled(_settings_panel, entry[0], volume)
	var toggles := HBoxContainer.new()
	var fullscreen := CheckBox.new()
	fullscreen.text = "Fullscreen"
	fullscreen.button_pressed = Settings.fullscreen
	fullscreen.toggled.connect(func(on):
		Settings.fullscreen = on
		_apply_settings())
	toggles.add_child(fullscreen)
	var vsync := CheckBox.new()
	vsync.text = "VSync"
	vsync.button_pressed = Settings.vsync
	vsync.toggled.connect(func(on):
		Settings.vsync = on
		_apply_settings())
	toggles.add_child(vsync)
	_settings_panel.add_child(toggles)


func _apply_settings() -> void:
	Settings.apply()
	Settings.save()


func _save_look() -> void:
	Net.local_name = Net.sanitize_name(_name_edit.text)
	Net.local_look = {"paint": _paint_button.color, "style": _style_option.selected, "number": int(_number_spin.value)}
	if DisplayServer.get_name() != "headless":
		Net.save_settings()


func _labeled(parent: Node, text: String, control: Control) -> Control:
	var row := HBoxContainer.new()
	var label := Label.new()
	label.text = text
	label.custom_minimum_size = Vector2(140, 0)
	row.add_child(label)
	control.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	row.add_child(control)
	parent.add_child(row)
	return control


func _spin(min_value: int, max_value: int, value: int) -> SpinBox:
	var spin := SpinBox.new()
	spin.min_value = min_value
	spin.max_value = max_value
	spin.value = value
	spin.rounded = true
	return spin


func _button(parent: Node, text: String, action: Callable) -> Button:
	var button := Button.new()
	button.text = text
	button.pressed.connect(action)
	parent.add_child(button)
	return button


func _show_lobby() -> void:
	_main.visible = false
	_lobby.visible = true
	_lobby_options.visible = Net.is_host()
	_lobby_bots.set_value_no_signal(Game.bot_count)
	_lobby_track.select(Game.paving)
	_refresh_lobby()
	_address_panel.visible = Net.is_host()
	_address_timer = 0.0
	_start_button.visible = Net.is_host()
	if _start_button.visible:
		_start_button.grab_focus()


## Tells the host what friends should type, with a copy button for each.
func _refresh_addresses() -> void:
	var found := JoinAddress.find()
	if found == _shown_addresses and _address_panel.get_child_count() > 0:
		return  # leave the buttons alone so focus isn't lost
	_shown_addresses = found
	for child in _address_panel.get_children():
		child.free()
	var heading := Label.new()
	_address_panel.add_child(heading)
	if found.is_empty():
		heading.text = "No network found. Connect to your network or VPN and the address to share will appear here."
		heading.autowrap_mode = TextServer.AUTOWRAP_WORD
		return
	heading.text = "Friends join by typing this into \"Host address\":"
	for entry in found:
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 12)
		_address_panel.add_child(row)
		var to_type := JoinAddress.to_type(entry.address, int(_port_spin.value), Net.DEFAULT_PORT)
		var address := Label.new()
		address.text = to_type
		address.add_theme_font_size_override("font_size", 34 if entry == found[0] else 20)
		row.add_child(address)
		var network := Label.new()
		network.text = ("VPN (%s)" if entry.vpn else "Home network (%s)") % entry.network
		network.modulate.a = 0.7
		network.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		row.add_child(network)
		_button(row, "Copy", func():
			DisplayServer.clipboard_set(to_type)
			_set_status("Copied %s" % to_type))
	if not _start_button.has_focus():
		_start_button.grab_focus()


func _refresh_lobby() -> void:
	var names := PackedStringArray()
	var ids := Net.roster.keys()
	ids.sort()
	for id in ids:
		names.append(("%s (host)" if id == 1 else "%s") % Net.roster[id].name)
	var role := "Hosting" if Net.is_host() else "Joined"
	_roster_label.text = "%s. Players (%d/%d):\n  %s" % [role, ids.size(), Net.MAX_PLAYERS, "\n  ".join(names)]
	if Net.is_client():
		_set_status("Waiting for the host. If a round is running, you'll be in the next one.")


func _set_status(text: String) -> void:
	_status.text = text
	if DisplayServer.get_name() == "headless" and not text.is_empty():
		print("[menu] ", text)


static func _looks_like_hostname(text: String) -> bool:
	if text.length() > 253:
		return false
	for c in text:
		if not (c.is_valid_identifier() or c == "-" or c == "." or c.is_valid_int()):
			return false
	return true


func _handle_command_line() -> void:
	var args := OS.get_cmdline_user_args()
	for arg in args:
		if arg.begins_with("--port="):
			_port_spin.value = clampi(int(arg.get_slice("=", 1)), 1024, 65535)
		elif arg.begins_with("--bots="):
			_bots_spin.value = clampi(int(arg.get_slice("=", 1)), 0, Game.MAX_BOTS)
		elif arg.begins_with("--seed="):
			Game.seed_override = absi(int(arg.get_slice("=", 1)))
		elif arg.begins_with("--track="):
			var index := OvalTrack.PAVING_NAMES.map(func(n): return n.to_lower()).find(arg.get_slice("=", 1).to_lower())
			if index >= 0:
				Game.paving = index
				_track_option.select(index)
		elif arg.begins_with("--autostart="):
			_autostart_players = clampi(int(arg.get_slice("=", 1)), 1, Net.MAX_PLAYERS)
	for arg in args:
		if arg == "--host":
			_on_host()
		elif arg.begins_with("--join="):
			_on_join(arg.get_slice("=", 1))
		elif arg == "--offline":
			_on_offline()
