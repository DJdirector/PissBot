// Sticky: a message the bot keeps as the newest message in a channel, for
// rules, info or announcements. When people talk, the bot posts a fresh copy
// and deletes the old one. To stay quiet and inside Discord's rate limits it
// waits until the channel has been quiet for a few seconds (the wait restarts
// with every new message), or until enough messages have piled up in a busy
// channel.
//   /sticky set      create or replace the sticky in a channel
//   /sticky remove   delete it
//   /sticky list     show every sticky in the server
// Needs the "sticky" feature in /permissions (administrators until given to a
// role). The bot needs View Channel and Send Messages in the channel, and
// Embed Links for embed stickies.
#include "sticky.h"
#include "module.h"
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <sstream>

namespace {

const char *kFeature = "sticky";
const uint32_t kEmbedColor = 0x5865F2;

int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// What the bot remembers about each sticky channel while it runs.
struct State {
  uint64_t guild = 0;
  sticky::Timing timing;
  bool busy = false; // a repost is in flight
};

std::mutex g_mutex;
std::map<uint64_t, State> g_state; // channel -> state
bool g_loaded = false;

// Fills g_state from the database the first time it is needed. The caller
// holds g_mutex.
void ensure_loaded(Database &db) {
  if (g_loaded)
    return;
  g_loaded = true;
  for (const Sticky &s : db.sticky_list(0)) {
    State &st = g_state[s.channel_id];
    st.guild = s.guild_id;
    st.timing.delay_s = s.delay_s;
    st.timing.max_messages = s.max_messages;
  }
}

void forget(uint64_t channel) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_state.erase(channel);
}

// Posts a fresh copy of the sticky and deletes the previous one. `done` (if
// given) is told whether the post worked. The caller has already marked the
// channel busy.
void post_sticky(dpp::cluster &bot, Database &db, uint64_t channel,
                 std::function<void(bool, std::string)> done = nullptr) {
  Sticky s;
  if (!db.sticky_get(channel, s)) {
    forget(channel);
    if (done)
      done(false, "there is no sticky in that channel");
    return;
  }

  dpp::message msg(channel, "");
  if (s.use_embed) {
    dpp::embed e;
    e.set_description(s.content).set_color(kEmbedColor);
    if (!s.title.empty())
      e.set_title(s.title);
    msg.add_embed(e);
  } else {
    msg.set_content(s.content);
  }
  msg.set_allowed_mentions(false, false, false,
                           false); // show mentions, never ping

  const uint64_t old = s.last_message_id;
  bot.message_create(msg, [&bot, &db, channel, old,
                           done](const dpp::confirmation_callback_t &cb) {
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      auto it = g_state.find(channel);
      if (it != g_state.end()) {
        it->second.busy = false;
        it->second.timing.pending = 0;
        it->second.timing.last_post_ms = now_ms();
      }
    }
    if (cb.is_error()) {
      const int code = cb.get_error().code;
      if (code == 10003) { // the channel was deleted
        db.sticky_remove(channel);
        forget(channel);
      } else if (code != 50013 && code != 50001) {
        bot.log(dpp::ll_warning, "Couldn't post the sticky in " +
                                     std::to_string(channel) + ": " +
                                     cb.get_error().message);
      }
      if (done)
        done(false, code == 50013 || code == 50001
                        ? "I can't send messages there. Give my role View "
                          "Channel and Send Messages (and Embed Links for "
                          "embeds) in that channel"
                        : cb.get_error().message);
      return;
    }
    db.sticky_set_last_message(channel, std::get<dpp::message>(cb.value).id);
    if (old != 0)
      bot.message_delete(old, channel,
                         [](const dpp::confirmation_callback_t &) {});
    if (done)
      done(true, "");
  });
}

class StickyModule : public Module {
public:
  std::string id() const override { return "sticky"; }
  std::string name() const override { return "Sticky"; }
  std::string description() const override {
    return "Messages that stay at the bottom of a channel";
  }

  std::vector<dpp::slashcommand> commands(dpp::snowflake a) const override {
    dpp::slashcommand cs("sticky", "Keep a message at the bottom of a channel",
                         a);

    dpp::command_option set(dpp::co_sub_command, "set",
                            "Create or replace a channel's sticky message");
    set.add_option(dpp::command_option(dpp::co_string, "message",
                                       "The text (write \\n for a new line)",
                                       true)
                       .set_max_length(2000));
    set.add_option(add_text_channels(dpp::command_option(
        dpp::co_channel, "channel", "Channel (default: this one)", false)));
    set.add_option(dpp::command_option(dpp::co_boolean, "embed",
                                       "Show it as an embed", false));
    set.add_option(dpp::command_option(dpp::co_string, "title",
                                       "Embed title (embeds only)", false)
                       .set_max_length(256));
    set.add_option(
        dpp::command_option(dpp::co_integer, "quiet_seconds",
                            "Repost after this many quiet seconds, default " +
                                std::to_string(sticky::kDefaultDelaySeconds),
                            false)
            .set_min_value(int64_t(sticky::kMinDelaySeconds))
            .set_max_value(int64_t(sticky::kMaxDelaySeconds)));
    set.add_option(
        dpp::command_option(dpp::co_integer, "max_messages",
                            "...or after this many messages, default " +
                                std::to_string(sticky::kDefaultMaxMessages),
                            false)
            .set_min_value(int64_t(sticky::kMinMaxMessages))
            .set_max_value(int64_t(sticky::kMaxMaxMessages)));
    cs.add_option(set);

    dpp::command_option remove(dpp::co_sub_command, "remove",
                               "Stop and delete a channel's sticky message");
    remove.add_option(add_text_channels(dpp::command_option(
        dpp::co_channel, "channel", "Channel (default: this one)", false)));
    cs.add_option(remove);

    cs.add_option(
        dpp::command_option(dpp::co_sub_command, "list",
                            "Show every sticky message in this server"));
    return {cs};
  }

  bool on_slash(Ctx &ctx, const dpp::slashcommand_t &event) override {
    if (event.command.get_command_name() != "sticky")
      return false;
    if (!has_access(ctx.db, event.command, kFeature)) {
      event.reply(no_permission_message());
      return true;
    }
    const auto &data = event.command.get_command_interaction();
    const std::string sub = data.options.empty() ? "" : data.options[0].name;
    if (sub == "set")
      set(ctx, event, data.options[0].options);
    else if (sub == "remove")
      remove(ctx, event, data.options[0].options);
    else
      list(ctx, event);
    return true;
  }

private:
  static dpp::command_option add_text_channels(dpp::command_option o) {
    return o.add_channel_type(dpp::CHANNEL_TEXT)
        .add_channel_type(dpp::CHANNEL_ANNOUNCEMENT);
  }

  static uint64_t
  channel_option(const dpp::slashcommand_t &event,
                 const std::vector<dpp::command_data_option> &opts) {
    for (const auto &o : opts)
      if (o.name == "channel")
        return std::get<dpp::snowflake>(o.value);
    return event.command.channel_id;
  }

  void set(Ctx &ctx, const dpp::slashcommand_t &event,
           const std::vector<dpp::command_data_option> &opts) {
    Database &db = ctx.db;
    Sticky s;
    s.guild_id = event.command.guild_id;
    s.channel_id = channel_option(event, opts);
    s.delay_s = sticky::kDefaultDelaySeconds;
    s.max_messages = sticky::kDefaultMaxMessages;
    for (const auto &o : opts) {
      if (o.name == "message")
        s.content = sticky::unescape_newlines(std::get<std::string>(o.value));
      else if (o.name == "embed")
        s.use_embed = std::get<bool>(o.value);
      else if (o.name == "title")
        s.title = std::get<std::string>(o.value);
      else if (o.name == "quiet_seconds")
        s.delay_s = static_cast<int>(std::get<int64_t>(o.value));
      else if (o.name == "max_messages")
        s.max_messages = static_cast<int>(std::get<int64_t>(o.value));
    }
    if (s.content.find_first_not_of(" \n") == std::string::npos) {
      event.reply(ephemeral_text("The message can't be empty."));
      return;
    }

    // Replacing keeps the old copy's ID so it gets deleted when the new one
    // lands
    Sticky existing;
    const bool replacing = db.sticky_get(s.channel_id, existing);
    if (replacing && existing.guild_id != s.guild_id) {
      event.reply(ephemeral_text("That channel isn't in this server."));
      return;
    }
    if (!replacing && db.sticky_count(s.guild_id) >= sticky::kMaxPerGuild) {
      event.reply(ephemeral_text("This server already has " +
                                 std::to_string(sticky::kMaxPerGuild) +
                                 " stickies. Remove one with /sticky remove."));
      return;
    }
    if (replacing)
      s.last_message_id = existing.last_message_id;
    if (!db.sticky_set(s)) {
      event.reply(ephemeral_text("Couldn't save that."));
      return;
    }

    {
      std::lock_guard<std::mutex> lock(g_mutex);
      ensure_loaded(db);
      State &st = g_state[s.channel_id];
      st.guild = s.guild_id;
      st.timing = sticky::Timing{};
      st.timing.delay_s = s.delay_s;
      st.timing.max_messages = s.max_messages;
      st.busy = true; // the post below
    }

    event.thinking(true);
    const uint64_t channel = s.channel_id;
    const int delay = s.delay_s, burst = s.max_messages;
    post_sticky(
        ctx.bot, db, channel,
        [event, channel, delay, burst](bool ok, std::string error) {
          event.edit_original_response(dpp::message(
              ok ? "Sticky saved in <#" + std::to_string(channel) +
                       ">. It reposts after " + std::to_string(delay) +
                       " quiet seconds, or " + std::to_string(burst) +
                       " messages in a busy channel."
                 : "I saved the sticky but couldn't post it: " + error + "."));
        });
  }

  void remove(Ctx &ctx, const dpp::slashcommand_t &event,
              const std::vector<dpp::command_data_option> &opts) {
    Database &db = ctx.db;
    const uint64_t channel = channel_option(event, opts);
    Sticky s;
    if (!db.sticky_get(channel, s) || s.guild_id != event.command.guild_id) {
      event.reply(ephemeral_text("There's no sticky in <#" +
                                 std::to_string(channel) + ">."));
      return;
    }
    db.sticky_remove(channel);
    forget(channel);
    if (s.last_message_id != 0)
      ctx.bot.message_delete(s.last_message_id, channel,
                             [](const dpp::confirmation_callback_t &) {});
    event.reply(ephemeral_text("Removed the sticky in <#" +
                               std::to_string(channel) + ">."));
  }

  void list(Ctx &ctx, const dpp::slashcommand_t &event) {
    auto all = ctx.db.sticky_list(event.command.guild_id);
    if (all.empty()) {
      event.reply(
          ephemeral_text("No stickies yet. Make one with /sticky set."));
      return;
    }
    std::ostringstream out;
    out << "**Sticky messages (" << all.size() << ")**\n";
    for (const Sticky &s : all) {
      out << "<#" << s.channel_id << ">" << (s.use_embed ? " (embed)" : "")
          << ", " << s.delay_s << "s / " << s.max_messages
          << " msgs: " << sticky::preview(s.content, 60) << "\n";
    }
    std::string text = out.str();
    if (text.size() > 1900)
      text = text.substr(0, 1900) + "...";
    dpp::message m(text);
    m.set_flags(dpp::m_ephemeral);
    event.reply(m);
  }
};

} // namespace

void sticky_note_message(Ctx &ctx, const dpp::message_create_t &event) {
  const uint64_t channel = event.msg.channel_id;
  uint64_t guild = 0;
  bool post_now = false;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    ensure_loaded(ctx.db);
    auto it = g_state.find(channel);
    if (it == g_state.end())
      return;
    State &st = it->second;
    guild = st.guild;
    st.timing.pending++;
    st.timing.last_activity_ms = now_ms();
    if (!st.busy && sticky::due(st.timing, now_ms())) {
      st.busy = true;
      post_now = true;
    }
  }
  if (!post_now)
    return;
  if (!module_enabled(ctx.db, guild, "sticky")) {
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = g_state.find(channel);
    if (it != g_state.end())
      it->second.busy = false;
    return;
  }
  post_sticky(ctx.bot, ctx.db, channel);
}

void sticky_tick(Ctx &ctx) {
  std::vector<std::pair<uint64_t, uint64_t>> ready; // channel, guild
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    ensure_loaded(ctx.db);
    const int64_t now = now_ms();
    for (auto &[channel, st] : g_state) {
      if (!st.busy && sticky::due(st.timing, now)) {
        st.busy = true;
        ready.emplace_back(channel, st.guild);
      }
    }
  }
  for (const auto &[channel, guild] : ready) {
    if (!module_enabled(ctx.db, guild, "sticky")) {
      std::lock_guard<std::mutex> lock(g_mutex);
      auto it = g_state.find(channel);
      if (it != g_state.end()) {
        it->second.busy = false;
        it->second.timing.pending = 0; // don't re-check every tick
      }
      continue;
    }
    post_sticky(ctx.bot, ctx.db, channel);
  }
}

std::unique_ptr<Module> make_sticky_module() {
  return std::make_unique<StickyModule>();
}
