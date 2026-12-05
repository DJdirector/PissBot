#ifndef DATABASE_H
#define DATABASE_H

#include <cstdint>
#include <set>
#include <sqlite3.h>
#include <string>
#include <utility>
#include <vector>

// A sticky message: the bot keeps it as the newest message in its channel.
struct Sticky {
  uint64_t guild_id = 0;
  uint64_t channel_id = 0;
  std::string content;
  std::string title; // embeds only
  bool use_embed = false;
  int delay_s = 10;             // repost after this many quiet seconds...
  int max_messages = 10;        // ...or after this many messages
  uint64_t last_message_id = 0; // the copy currently in the channel
};

struct YouTubeSub {
  uint64_t guild_id;
  std::string yt_channel_id;
  std::string video_message;
  std::string stream_message;
  std::string ping_role_id;
  bool ignore_shorts;
  bool use_embed;
  std::string channel_name; // "" until looked up from the feed
};

struct WarningEntry {
  int64_t id;
  uint64_t mod_id;
  std::string reason;
  int64_t created_at;
};

struct Answer {
  std::string trigger;
  std::string response;
  bool contains; // false = whole message only, true = anywhere in message
};

struct LevelRole {
  int level;
  uint64_t role_id;
};

class Database {
public:
  explicit Database(const std::string &db_path);
  ~Database();

  bool init();

  // Guild Configuration
  bool set_notification_channel(uint64_t guild_id, uint64_t channel_id);
  uint64_t get_notification_channel(uint64_t guild_id);

  // YouTube Subscriptions
  bool add_youtube_channel(const YouTubeSub &sub);
  bool remove_youtube_channel(uint64_t guild_id,
                              const std::string &yt_channel_id);
  std::vector<YouTubeSub> get_guild_youtube_subscriptions(uint64_t guild_id);
  std::vector<YouTubeSub> get_all_youtube_subscriptions();
  // The name is the same for every server tracking the channel.
  bool set_youtube_channel_name(const std::string &yt_channel_id,
                                const std::string &name);

  // YouTube Video Cache
  std::string get_last_posted_video(const std::string &yt_channel_id);
  bool set_last_posted_video(const std::string &yt_channel_id,
                             const std::string &video_id);

  // XP System
  bool add_xp(uint64_t guild_id, uint64_t user_id, int amount);
  bool remove_xp(uint64_t guild_id, uint64_t user_id, int amount);
  // Takes `amount` XP only if the user has at least that much (all or
  // nothing, checked atomically). Returns false when they can't afford it.
  bool spend_xp(uint64_t guild_id, uint64_t user_id, int amount);
  int get_xp(uint64_t guild_id, uint64_t user_id);
  std::vector<std::pair<uint64_t, int>> get_top_xp(uint64_t guild_id,
                                                   int limit = 10);

  bool set_xp_leaderboard_channel(uint64_t guild_id, uint64_t channel_id);
  uint64_t get_xp_leaderboard_channel(uint64_t guild_id);

  bool set_last_leaderboard_message_id(uint64_t guild_id, uint64_t message_id);
  uint64_t get_last_leaderboard_message_id(uint64_t guild_id);

  int get_rank(uint64_t guild_id, uint64_t user_id);
  std::vector<uint64_t> get_leaderboard_guilds();

  // Piss tokens: the casino's own currency, separate from XP
  int64_t token_balance(uint64_t guild_id, uint64_t user_id);
  bool token_add(uint64_t guild_id, uint64_t user_id, int64_t amount);
  // All or nothing: takes the tokens only if the user has enough.
  bool token_spend(uint64_t guild_id, uint64_t user_id, int64_t amount);
  // Gives `amount` tokens unless the last claim was less than
  // `cooldown_seconds` before `now`. Returns whether it paid out.
  bool token_claim_daily(uint64_t guild_id, uint64_t user_id, int64_t amount,
                         int64_t now, int64_t cooldown_seconds);
  // Unix time of the last daily claim (0 = never).
  int64_t token_last_daily(uint64_t guild_id, uint64_t user_id);
  // Admin helpers. token_set replaces the balance (amount >= 0).
  bool token_set(uint64_t guild_id, uint64_t user_id, int64_t amount);
  // Takes up to `amount` tokens and never goes below zero. Returns how many
  // were actually taken (0 when the user had none).
  int64_t token_take(uint64_t guild_id, uint64_t user_id, int64_t amount);
  // Highest balances first (accounts with 0 tokens are left out).
  std::vector<std::pair<uint64_t, int64_t>> token_top(uint64_t guild_id,
                                                      int limit = 10);
  // 1 = richest. 0 when the user has no tokens.
  int token_rank(uint64_t guild_id, uint64_t user_id);

  // Sticky messages: one per channel, kept at the bottom of the channel
  bool sticky_set(const Sticky &sticky); // adds or replaces
  bool sticky_get(uint64_t channel_id, Sticky &out);
  bool sticky_remove(uint64_t channel_id);
  bool sticky_set_last_message(uint64_t channel_id, uint64_t message_id);
  int sticky_count(uint64_t guild_id);
  // One guild's stickies, or every guild's when guild_id is 0.
  std::vector<Sticky> sticky_list(uint64_t guild_id);

  // Members the bot is "bothering" with a reaction on every message they send
  bool bother_set(uint64_t guild_id, uint64_t user_id, const std::string &emoji,
                  int64_t until);
  bool bother_clear(uint64_t guild_id, uint64_t user_id);
  // The emoji to react with, or "" when the member isn't being bothered (or
  // the time is up, which also removes the entry).
  std::string bother_emoji(uint64_t guild_id, uint64_t user_id, int64_t now);

  // Members the bot gave the timeout role to (and when their timeout ends)
  bool timeout_track(uint64_t guild_id, uint64_t user_id, int64_t until);
  bool timeout_untrack(uint64_t guild_id, uint64_t user_id);
  bool timeout_tracked(uint64_t guild_id, uint64_t user_id);
  // Tracked members whose timeout has ended by `now` (guild, user)
  std::vector<std::pair<uint64_t, uint64_t>> timeout_due(int64_t now);

  // Members who joined the casino by reacting to the sign-up message
  bool casino_member_add(uint64_t guild_id, uint64_t user_id, int64_t now);
  bool casino_member_remove(uint64_t guild_id, uint64_t user_id);
  int casino_member_count(uint64_t guild_id);

  // Level Role Rewards
  bool add_level_role(uint64_t guild_id, int level, uint64_t role_id);
  bool remove_level_role(uint64_t guild_id, int level);
  std::vector<LevelRole> get_level_roles(uint64_t guild_id);

  // Custom Commands
  bool set_custom_command(uint64_t guild_id, const std::string &name,
                          const std::string &response);
  bool remove_custom_command(uint64_t guild_id, const std::string &name);
  std::string get_custom_command(uint64_t guild_id, const std::string &name);
  std::vector<std::string> list_custom_commands(uint64_t guild_id);

  // Role-based command permissions
  bool set_permission_roles(uint64_t guild_id, const std::string &feature,
                            const std::vector<uint64_t> &roles);
  std::vector<uint64_t> get_permission_roles(uint64_t guild_id,
                                             const std::string &feature);

  // Answers (auto-replies to plain messages)
  bool set_answer(uint64_t guild_id, const std::string &trigger,
                  const std::string &response, bool contains);
  bool remove_answer(uint64_t guild_id, const std::string &trigger);
  std::vector<Answer> get_answers(uint64_t guild_id);

  // Modules enabled per guild (presence of a row = enabled)
  std::set<std::string> get_enabled_modules(uint64_t guild_id);
  bool set_enabled_modules(uint64_t guild_id,
                           const std::vector<std::string> &modules);

  // Small per-guild settings store for modules ("" = unset)
  std::string kv_get(uint64_t guild_id, const std::string &key);
  bool kv_set(uint64_t guild_id, const std::string &key,
              const std::string &value);
  // Guilds that have a non-empty value stored under `key`.
  std::vector<uint64_t> kv_guilds(const std::string &key);

  // Auto-incrementing counters ($(count))
  long long incr_counter(uint64_t guild_id, const std::string &key);

  // Moderation warnings
  int add_warning(uint64_t guild_id, uint64_t user_id, uint64_t mod_id,
                  const std::string &reason); // returns the new total
  std::vector<WarningEntry> get_warnings(uint64_t guild_id, uint64_t user_id);
  int clear_warnings(uint64_t guild_id, uint64_t user_id);

private:
  sqlite3 *db;
  std::string path;

  bool execute_query(const std::string &query);
  void run_migrations();
};

#endif // DATABASE_H
