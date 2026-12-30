// Bot-arena fight host (#651). Drives the existing rules core with a player
// file Cross wrote. Does not change encounter numbers or shipped rp_sim policies.

#include "rules/combat/encounter.hpp"
#include "rules/combat/rules_state.hpp"
#include "rules/combat/run.hpp"
#include "rules/core/catalog.hpp"
#include "rules/fight_replay.hpp"
#include "rules/io/fs_reader.hpp"
#include "rules/io/loaders.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>

#include <fcntl.h>
#include <vector>

namespace {

constexpr int kMaxTurns = 200;
constexpr int kMaxActions = 10000;

std::string json_escape(std::string_view text) {
	std::string out;
	out.push_back('"');
	for (unsigned char ch : text) {
		switch (ch) {
		case '"':
			out += "\\\"";
			break;
		case '\\':
			out += "\\\\";
			break;
		case '\n':
			out += "\\n";
			break;
		case '\r':
			out += "\\r";
			break;
		case '\t':
			out += "\\t";
			break;
		default:
			if (ch < 0x20) {
				char buf[8];
				std::snprintf(buf, sizeof(buf), "\\u%04x", ch);
				out += buf;
			} else {
				out.push_back(static_cast<char>(ch));
			}
		}
	}
	out.push_back('"');
	return out;
}

const char *kind_name(rp::ActionKind kind) {
	switch (kind) {
	case rp::ActionKind::PlayCard:
		return "play_card";
	case rp::ActionKind::EndTurn:
		return "end_turn";
	case rp::ActionKind::StartTurn:
		return "start_turn";
	case rp::ActionKind::None:
		break;
	}
	return "none";
}

std::string action_json(const rp::Action &action) {
	std::ostringstream out;
	out << "{\"kind\":" << json_escape(kind_name(action.kind))
		<< ",\"hand_index\":" << action.hand_index
		<< ",\"target_index\":" << action.target_index << "}";
	return out.str();
}

std::string observation_json(const rp::RulesState &state, const std::vector<rp::Action> &legal) {
	std::ostringstream out;
	out << "{\"type\":\"decide\",\"turn\":" << state.turn
		<< ",\"energy\":" << state.energy
		<< ",\"player_hp\":" << state.player_hp
		<< ",\"player_hp_max\":" << state.player_hp_max
		<< ",\"block\":" << state.block
		<< ",\"allure\":" << state.allure
		<< ",\"hand\":[";
	for (std::size_t i = 0; i < state.hand.size(); ++i) {
		if (i) {
			out << ',';
		}
		const rp::CardInstance &card = state.hand[i];
		std::string id = "?";
		int cost = 0;
		if (card.def >= 0 && card.def < static_cast<int>(state.catalog.cards.size())) {
			const rp::CardDef &def = state.catalog.cards[static_cast<std::size_t>(card.def)];
			id = def.id;
			cost = rp::effective_card_cost(def, state.stance);
		}
		out << "{\"hand_index\":" << i << ",\"id\":" << json_escape(id) << ",\"cost\":" << cost << "}";
	}
	out << "],\"enemies\":[";
	for (std::size_t i = 0; i < state.enemies.size(); ++i) {
		if (i) {
			out << ',';
		}
		const rp::EnemyState &enemy = state.enemies[i];
		out << "{\"index\":" << i << ",\"hp\":" << enemy.hp << ",\"hp_max\":" << enemy.hp_max
			<< ",\"block\":" << enemy.block << ",\"intent_amount\":" << enemy.intent_amount << "}";
	}
	out << "],\"legal_actions\":[";
	for (std::size_t i = 0; i < legal.size(); ++i) {
		if (i) {
			out << ',';
		}
		out << action_json(legal[i]);
	}
	out << "]}";
	return out.str();
}

bool parse_int_field(std::string_view json, std::string_view key, int &out) {
	const std::string needle = std::string("\"") + std::string(key) + "\"";
	const auto pos = json.find(needle);
	if (pos == std::string_view::npos) {
		return false;
	}
	auto cursor = json.find(':', pos + needle.size());
	if (cursor == std::string_view::npos) {
		return false;
	}
	++cursor;
	while (cursor < json.size() && (json[cursor] == ' ' || json[cursor] == '\t')) {
		++cursor;
	}
	bool neg = false;
	if (cursor < json.size() && json[cursor] == '-') {
		neg = true;
		++cursor;
	}
	if (cursor >= json.size() || json[cursor] < '0' || json[cursor] > '9') {
		return false;
	}
	int value = 0;
	while (cursor < json.size() && json[cursor] >= '0' && json[cursor] <= '9') {
		value = value * 10 + (json[cursor] - '0');
		++cursor;
	}
	out = neg ? -value : value;
	return true;
}

bool parse_kind(std::string_view json, rp::ActionKind &kind) {
	if (json.find("play_card") != std::string_view::npos) {
		kind = rp::ActionKind::PlayCard;
		return true;
	}
	if (json.find("end_turn") != std::string_view::npos) {
		kind = rp::ActionKind::EndTurn;
		return true;
	}
	return false;
}

bool parse_action(std::string_view json, rp::Action &action) {
	if (!parse_kind(json, action.kind)) {
		return false;
	}
	action.hand_index = 0;
	action.target_index = 0;
	if (action.kind == rp::ActionKind::PlayCard) {
		if (!parse_int_field(json, "hand_index", action.hand_index)) {
			return false;
		}
		parse_int_field(json, "target_index", action.target_index);
	}
	return true;
}

struct PlayerPipe {
	pid_t pid = -1;
	int in_fd = -1;
	int out_fd = -1;
};

bool start_player(const std::string &python, const std::string &runner, const std::string &player,
		PlayerPipe &child, std::string &error) {
	int to_child[2];
	int from_child[2];
	if (::pipe(to_child) != 0 || ::pipe(from_child) != 0) {
		error = "cannot open player pipes";
		return false;
	}
	const pid_t pid = fork();
	if (pid < 0) {
		error = "cannot start player process";
		return false;
	}
	if (pid == 0) {
		dup2(to_child[0], STDIN_FILENO);
		dup2(from_child[1], STDOUT_FILENO);
		close(to_child[0]);
		close(to_child[1]);
		close(from_child[0]);
		close(from_child[1]);
		execlp(python.c_str(), python.c_str(), runner.c_str(), player.c_str(), static_cast<char *>(nullptr));
		_exit(127);
	}
	close(to_child[0]);
	close(from_child[1]);
	child.pid = pid;
	child.in_fd = to_child[1];
	child.out_fd = from_child[0];
	return true;
}

bool write_line(int fd, const std::string &line) {
	const std::string payload = line + "\n";
	return write(fd, payload.data(), payload.size()) == static_cast<ssize_t>(payload.size());
}

bool read_line(int fd, std::string &line) {
	line.clear();
	char ch = 0;
	while (true) {
		const ssize_t n = read(fd, &ch, 1);
		if (n <= 0) {
			return !line.empty();
		}
		if (ch == '\n') {
			return true;
		}
		if (ch != '\r') {
			line.push_back(ch);
		}
		if (line.size() > 65536) {
			return false;
		}
	}
}

void stop_player(PlayerPipe &pipe) {
	if (pipe.in_fd >= 0) {
		write_line(pipe.in_fd, "{\"type\":\"end\"}");
		close(pipe.in_fd);
		pipe.in_fd = -1;
	}
	if (pipe.out_fd >= 0) {
		close(pipe.out_fd);
		pipe.out_fd = -1;
	}
	if (pipe.pid > 0) {
		int status = 0;
		waitpid(pipe.pid, &status, 0);
		pipe.pid = -1;
	}
}

void fail(const std::string &error) {
	std::cout << "{\"ok\":false,\"error\":" << json_escape(error) << "}\n";
}

const char *need(int argc, char **argv, int &i, const char *flag) {
	if (i + 1 >= argc) {
		std::cerr << flag << " needs a value\n";
		return nullptr;
	}
	return argv[++i];
}

}  // namespace

int main(int argc, char **argv) {
	std::string cards;
	std::string deck;
	std::string encounter_path;
	std::string player;
	std::string python = "python3";
	std::string runner;
	std::uint64_t seed = 1;
	for (int i = 1; i < argc; ++i) {
		const std::string arg = argv[i];
		if (arg == "--seed") {
			const char *value = need(argc, argv, i, "--seed");
			if (value == nullptr) {
				return 1;
			}
			seed = std::strtoull(value, nullptr, 10);
		} else if (arg == "--cards") {
			const char *value = need(argc, argv, i, "--cards");
			if (value == nullptr) {
				return 1;
			}
			cards = value;
		} else if (arg == "--deck") {
			const char *value = need(argc, argv, i, "--deck");
			if (value == nullptr) {
				return 1;
			}
			deck = value;
		} else if (arg == "--encounter") {
			const char *value = need(argc, argv, i, "--encounter");
			if (value == nullptr) {
				return 1;
			}
			encounter_path = value;
		} else if (arg == "--player") {
			const char *value = need(argc, argv, i, "--player");
			if (value == nullptr) {
				return 1;
			}
			player = value;
		} else if (arg == "--python") {
			const char *value = need(argc, argv, i, "--python");
			if (value == nullptr) {
				return 1;
			}
			python = value;
		} else if (arg == "--runner") {
			const char *value = need(argc, argv, i, "--runner");
			if (value == nullptr) {
				return 1;
			}
			runner = value;
		} else {
			std::cerr << "unknown argument " << arg << "\n";
			return 1;
		}
	}
	if (cards.empty() || deck.empty() || encounter_path.empty() || player.empty() || runner.empty()) {
		fail("need --cards --deck --encounter --player --runner");
		return 1;
	}

	const rp::FsReader disk;
	const rp::DeckCatalogResult catalog = rp::load_catalog_dir(disk, cards, deck);
	if (!catalog.ok) {
		fail("cards: " + catalog.error);
		return 1;
	}
	const rp::EncounterFileResult encounter = rp::load_encounter_file(disk, encounter_path);
	if (!encounter.ok) {
		fail("encounter: " + encounter.error);
		return 1;
	}

	PlayerPipe pipe;
	std::string error;
	if (!start_player(python, runner, player, pipe, error)) {
		fail(error);
		return 1;
	}

	rp::RulesState state = rp::make_encounter(seed, catalog.catalog, encounter.encounter);
	rp::ReplayLog log;
	int actions = 0;
	std::string outcome;
	while (true) {
		if (rp::fight_won(state)) {
			outcome = "win";
			break;
		}
		if (rp::fight_lost(state)) {
			outcome = "loss";
			break;
		}
		if (state.turn >= kMaxTurns || actions >= kMaxActions) {
			outcome = "timeout";
			break;
		}
		if (!state.player_phase) {
			const rp::Action start{rp::ActionKind::StartTurn, 0, 0};
			state = rp::step(state, start, log);
			++actions;
			continue;
		}
		const std::vector<rp::Action> legal = rp::legal_actions(state);
		if (!write_line(pipe.in_fd, observation_json(state, legal))) {
			stop_player(pipe);
			fail("player closed before a decision");
			return 1;
		}
		std::string reply;
		if (!read_line(pipe.out_fd, reply)) {
			stop_player(pipe);
			fail("player produced no action");
			return 1;
		}
		rp::Action action;
		if (!parse_action(reply, action) || !rp::is_action_legal(state, action)) {
			stop_player(pipe);
			fail("player returned an illegal action");
			return 1;
		}
		state = rp::step(state, action, log);
		++actions;
	}
	stop_player(pipe);
	std::cout << "{\"ok\":true,\"engine\":\"rules_core\",\"seed\":" << seed
			  << ",\"outcome\":" << json_escape(outcome)
			  << ",\"turns\":" << state.turn
			  << ",\"player_hp\":" << state.player_hp
			  << ",\"actions\":" << actions << "}\n";
	return 0;
}
