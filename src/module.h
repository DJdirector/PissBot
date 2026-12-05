#pragma once
#include "common.h"
#include "database.h"
#include <dpp/dpp.h>
#include <memory>
#include <set>
#include <string>
#include <vector>

struct Ctx {
  dpp::cluster &bot;
  Database &db;
};

// A switchable feature. Each guild enables modules in /setup. Slash commands
// are only registered in guilds where the module is on, and event handlers
// only run there. Handlers return true when they consumed the event.
class Module {
public:
  virtual ~Module() = default;
  virtual std::string id() const = 0;
  virtual std::string name() const = 0;
  virtual std::string description() const = 0;
  virtual std::vector<dpp::slashcommand>
  commands(dpp::snowflake app_id) const = 0;

  virtual bool on_slash(Ctx &, const dpp::slashcommand_t &) { return false; }
  virtual bool on_select(Ctx &, const dpp::select_click_t &) { return false; }
  virtual bool on_button(Ctx &, const dpp::button_click_t &) { return false; }
  virtual bool on_form(Ctx &, const dpp::form_submit_t &) { return false; }
  virtual bool on_message(Ctx &, const dpp::message_create_t &) {
    return false;
  }
  virtual void on_member_join(Ctx &, const dpp::guild_member_add_t &) {}
  virtual void on_member_leave(Ctx &, const dpp::guild_member_remove_t &) {}
  virtual void on_member_update(Ctx &, const dpp::guild_member_update_t &) {}
  virtual void on_reaction_add(Ctx &, const dpp::message_reaction_add_t &) {}
  virtual void on_reaction_remove(Ctx &,
                                  const dpp::message_reaction_remove_t &) {}
};

// Registry of all toggleable modules (order = order shown in /setup).
const std::vector<std::unique_ptr<Module>> &all_modules();
Module *find_module(const std::string &id);
bool module_enabled(Database &db, uint64_t guild_id, const std::string &id);

// Always-on commands: /ping /setup /bot_status /permissions
std::vector<dpp::slashcommand> core_commands(dpp::snowflake app_id);

// Registers core commands plus those of enabled modules in one guild.
void sync_guild_commands(Ctx &ctx, uint64_t guild_id);

// Factories (one per module file).
std::unique_ptr<Module> make_levels_module();
std::unique_ptr<Module> make_social_module();
std::unique_ptr<Module> make_commands_module();
std::unique_ptr<Module> make_answers_module();
std::unique_ptr<Module> make_moderation_module();
std::unique_ptr<Module> make_welcome_module();
std::unique_ptr<Module> make_roles_module();
std::unique_ptr<Module> make_casino_module();
std::unique_ptr<Module> make_misc_module();
std::unique_ptr<Module> make_sticky_module();

// ---- Casino helpers used by /setup and the 5-minute timer
// (modules/casino.cpp)

// Remembers the channel where games are played; games only work there.
// Posts a short welcome in it.
void casino_set_channel(Ctx &ctx, uint64_t guild_id, uint64_t channel_id);
// Sets the live casino leaderboard channel and draws the leaderboard there.
void casino_set_leaderboard_channel(Ctx &ctx, uint64_t guild_id,
                                    uint64_t channel_id);
// Posts the sign-up message (members react with the casino emoji to join).
void casino_post_signup(Ctx &ctx, uint64_t guild_id, uint64_t channel_id);
// Redraws the live casino leaderboard of every guild that has one.
void casino_refresh_leaderboards(Ctx &ctx);

// ---- Sticky messages (modules/sticky.cpp)

// Counts a new message in a channel that has a sticky. Called for every guild
// message (bots included, except this bot's own) so the sticky can be reposted.
void sticky_note_message(Ctx &ctx, const dpp::message_create_t &event);
// Reposts stickies that are due (runs on a timer).
void sticky_tick(Ctx &ctx);

// ---- Timeout role (modules/moderation.cpp): members who are timed out get the
// role set with /timeoutrole, and lose it when the timeout ends.

// Catch-up for timeouts that started or ended while the bot was offline.
void timeout_role_scan_guild(Ctx &ctx, const dpp::guild &guild);
// Removes the role from members whose timeout has ended (runs on a timer).
void timeout_role_sweep(Ctx &ctx);
