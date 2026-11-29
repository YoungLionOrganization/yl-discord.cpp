// SPDX-License-Identifier: LGPL-3.0-or-later
// Copyright (C) 2026 Cavanshirpro
// Licensed under LGPL-3.0-or-later; see NOTICE, LICENSE and COPYING.
#include <yl/discord/commands.hpp>
#include <algorithm>
#include <cctype>
#include <deque>
#include <map>
#include <unordered_set>
#include <utility>

namespace yl::discord {
namespace {

bool space(char value) { return std::isspace(static_cast<unsigned char>(value)) != 0; }

// Consume one token so command lookup need not parse an unknown command's tail.
bool next_argument(std::string_view& text, std::string& value) {
    value.clear();
    char quote = '\0';
    bool escaped = false;
    bool started = false;
    std::size_t consumed = 0;
    for (char c : text) {
        ++consumed;
        if (escaped) {
            value += c;
            escaped = false;
        } else if (c == '\\' && quote != '\'') {
            escaped = true;
            started = true;
        } else if (quote != '\0') {
            if (c == quote) quote = '\0';
            else value += c;
        } else if (c == '\'' || c == '"') {
            quote = c;
            started = true;
        } else if (space(c)) {
            if (started) break;
        } else {
            value += c;
            started = true;
        }
    }
    if (escaped || quote != '\0')
        throw ArgumentError(escaped ? "Trailing escape in command arguments" : "Unclosed quote in command arguments");
    text.remove_prefix(consumed);
    return started;
}

void validate_name(const std::string& name) {
    if (name.empty() || std::any_of(name.begin(), name.end(), [](char c) {
            return space(c) || c == '\'' || c == '"' || c == '\\';
        })) {
        throw std::invalid_argument("Command names must be nonempty and contain no whitespace, quotes or backslashes");
    }
}

std::string format_help(const HelpRequest& request) {
    if (request.single_command) {
        if (request.commands.empty()) return "Unknown command.";
        const auto& info = request.commands.front();
        std::string result = request.prefix + info.name;
        if (!info.usage.empty()) result += " " + info.usage;
        if (!info.description.empty()) result += "\n" + info.description;
        if (!info.aliases.empty()) {
            result += "\nAliases:";
            for (const auto& alias : info.aliases) result += " " + request.prefix + alias;
        }
        return result;
    }
    std::string result = "Commands:";
    for (const auto& info : request.commands) {
        result += "\n" + request.prefix + info.name;
        if (!info.usage.empty()) result += " " + info.usage;
        if (!info.description.empty()) result += " - " + info.description;
    }
    return result;
}

} // namespace

struct Bot::Entry {
    std::shared_ptr<Cog> owner;
    Command command;
    using Clock = std::chrono::steady_clock;
    using Key = std::pair<int, std::uint64_t>;
    std::map<Key, std::deque<Clock::time_point>> buckets;
    bool implicit_help = false;

    CommandInfo info() const {
        return {command.name, command.options.aliases, command.options.description,
                command.options.usage, command.options.hidden};
    }

    Key key(const Context& context) const {
        switch (command.options.cooldown->scope) {
        case CooldownScope::global: return {0, 0};
        case CooldownScope::user: return {1, context.message.author.id.value()};
        case CooldownScope::channel: return {2, context.message.channel_id.value()};
        case CooldownScope::guild:
            if (context.message.guild_id) return {3, context.message.guild_id->value()};
            return {2, context.message.channel_id.value()};
        }
        throw std::logic_error("Invalid cooldown scope");
    }

    void consume(const Context& context) {
        if (!command.options.cooldown) return;
        const auto& cooldown = *command.options.cooldown;
        const auto now = Clock::now();
        const auto id = key(context);
        auto found = buckets.find(id);
        if (found == buckets.end()) {
            // Only expired buckets may be reclaimed: evicting active users bypasses limits.
            if (buckets.size() >= cooldown.max_buckets) {
                std::erase_if(buckets, [&](const auto& pair) {
                    return pair.second.empty() || now - pair.second.back() >= cooldown.per;
                });
            }
            if (buckets.size() >= cooldown.max_buckets) throw CooldownCapacityExceeded{};
            found = buckets.emplace(id, std::deque<Clock::time_point>{}).first;
        }
        auto& uses = found->second;
        while (!uses.empty() && now - uses.front() >= cooldown.per) uses.pop_front();
        if (uses.size() >= cooldown.rate) throw CommandOnCooldown(cooldown.per - (now - uses.front()));
        uses.push_back(now);
    }
};

std::vector<std::string> parse_arguments(std::string_view text) {
    std::vector<std::string> result;
    std::string current;
    while (next_argument(text, current)) result.push_back(std::move(current));
    return result;
}

task<Message> Context::send(std::string content) const {
    return Message::send_impl(message, std::move(content), false);
}

task<Message> Context::reply(std::string content) const { return message.reply(std::move(content)); }
task<Message> Context::send(MessageOptions options) const { return Message::send_impl(message, std::move(options), false); }
task<Message> Context::reply(MessageOptions options) const { return message.reply(std::move(options)); }

Bot::Bot(BotOptions options)
    : Client(ClientOptions{options.intents, options.connection}), prefix_(std::move(options.command_prefix)) {
    configure_commands(std::move(options.help));
}
Bot::Bot(std::shared_ptr<MessageTransport> transport, BotOptions options)
    : Client(std::move(transport), ClientOptions{options.intents, options.connection}), prefix_(std::move(options.command_prefix)) {
    configure_commands(std::move(options.help));
}

void Bot::configure_commands(std::optional<HelpOptions> help) {
    if (prefix_.empty() || std::any_of(prefix_.begin(), prefix_.end(), space)) {
        throw std::invalid_argument("Command prefix must be nonempty and contain no whitespace");
    }
    if (!help) return;
    const bool implicit_help = help->name == "help" && !help->provider;
    if (!help->provider) help->provider = std::make_shared<HelpCommand>();
    register_help_command(std::move(help->name), std::move(help->provider), implicit_help);
}

Bot& Bot::command(std::string name, std::function<task<>(Context)> callback, CommandOptions options) {
    register_command(Command{std::move(name), std::move(callback), std::move(options)});
    return *this;
}

void Bot::register_command(Command command, std::shared_ptr<Cog> owner, bool implicit_help) {
    if (!command.callback) {
        throw std::invalid_argument("Command callback cannot be empty");
    }
    for (const auto& check : command.options.checks)
        if (!check) throw std::invalid_argument("Command check cannot be empty");
    if (command.options.cooldown) {
        const auto& cooldown = *command.options.cooldown;
        if (cooldown.rate == 0 || cooldown.per <= std::chrono::milliseconds::zero() ||
            cooldown.per > std::chrono::hours(24 * 365) || cooldown.max_buckets == 0)
            throw std::invalid_argument("Cooldown requires positive rate/capacity and a period within one year");
        switch (cooldown.scope) {
        case CooldownScope::global: case CooldownScope::user: case CooldownScope::channel: case CooldownScope::guild: break;
        default: throw std::invalid_argument("Invalid cooldown scope");
        }
    }
    std::vector<std::string> names{command.name};
    names.insert(names.end(), command.options.aliases.begin(), command.options.aliases.end());
    std::unordered_set<std::string> unique;
    std::shared_ptr<Entry>* replaced_help = nullptr;
    for (const auto& name : names) {
        validate_name(name);
        const auto existing = commands_.find(name);
        if (!unique.insert(name).second || (existing != commands_.end() && !existing->second->implicit_help)) {
            throw std::invalid_argument("Duplicate command or alias: " + name);
        }
        if (existing != commands_.end()) replaced_help = &existing->second;
    }
    auto entry = std::make_shared<Entry>(Entry{std::move(owner), std::move(command), {}, implicit_help});
    try {
        for (auto& name : names) {
            commands_.try_emplace(std::move(name), entry);
        }
    } catch (...) {
        std::erase_if(commands_, [&](const auto& pair) { return pair.second == entry; });
        throw;
    }
    // Commit the replacement only after every new name was inserted. Rehash preserves references.
    if (replaced_help) *replaced_help = std::move(entry);
}

bool Bot::remove_cog(const std::shared_ptr<Cog>& cog) {
    if (!cog) return false;
    return std::erase_if(commands_, [&](const auto& pair) { return pair.second->owner == cog; }) != 0;
}

Bot& Bot::add_cog(std::shared_ptr<Cog> cog) {
    if (!cog) {
        throw std::invalid_argument("Cog cannot be null");
    }
    auto definitions = cog->commands();
    auto previous = commands_;
    try {
        for (auto& definition : definitions) {
            register_command(std::move(definition), cog);
        }
    } catch (...) {
        commands_ = std::move(previous);
        throw;
    }
    return *this;
}

bool Bot::remove_command(std::string_view name) {
    auto found = commands_.find(std::string(name));
    if (found == commands_.end()) {
        return false;
    }
    auto entry = found->second;
    std::erase_if(commands_, [&](const auto& pair) { return pair.second == entry; });
    return true;
}

std::vector<std::string> Bot::command_names() const {
    std::vector<std::string> names;
    for (const auto& [name, entry] : commands_) {
        if (name == entry->command.name) {
            names.push_back(name);
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::optional<CommandInfo> Bot::get_command(std::string_view name) const {
    auto found = commands_.find(std::string(name));
    if (found == commands_.end()) return std::nullopt;
    return found->second->info();
}

HelpRequest Bot::make_help_request(std::string_view name, bool public_only) const {
    HelpRequest request{prefix_, !name.empty(), {}};
    const auto append = [&](const Entry& entry) {
        const auto& options = entry.command.options;
        if (options.hidden && (public_only || !request.single_command)) return;
        if (public_only && !options.checks.empty()) return;
        request.commands.push_back(entry.info());
    };
    if (request.single_command) {
        if (auto entry = commands_.find(std::string(name)); entry != commands_.end()) {
            append(*entry->second);
        }
        return request;
    }
    for (const auto& [key, entry] : commands_) {
        if (key == entry->command.name) append(*entry);
    }
    std::ranges::sort(request.commands, {}, &CommandInfo::name);
    return request;
}

std::string Bot::help_text(std::string_view name) const {
    return format_help(make_help_request(name, false));
}

bool HelpCommand::visible(const Context&, const CommandInfo&) const { return true; }

std::string HelpCommand::render(const Context&, const HelpRequest& request) const {
    return format_help(request);
}

task<> HelpCommand::send(Context context, std::string text) {
    std::size_t begin = 0;
    while (begin < text.size()) {
        // A byte budget is conservative for Discord's UTF-16 character limit.
        auto end = (std::min)(begin + 1900, text.size());
        if (end < text.size()) {
            while (end > begin && (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80) --end;
            if (end == begin) end = (std::min)(begin + 1900, text.size());
            const auto newline = text.rfind('\n', end - 1);
            if (newline != std::string::npos && newline > begin) end = newline + 1;
        }
        co_await context.send(text.substr(begin, end - begin));
        begin = end;
    }
}

task<> HelpCommand::on_error(Context, std::exception_ptr error) {
    std::rethrow_exception(error);
    co_return;
}

Bot& Bot::add_help_command(std::string name) {
    return add_help_command(std::move(name), std::make_shared<HelpCommand>());
}

Bot& Bot::add_help_command(std::string name, std::shared_ptr<HelpCommand> provider) {
    if (!provider) throw std::invalid_argument("Help provider cannot be null");
    register_help_command(std::move(name), std::move(provider), false);
    std::erase_if(commands_, [](const auto& pair) { return pair.second->implicit_help; });
    return *this;
}

void Bot::register_help_command(std::string name, std::shared_ptr<HelpCommand> provider, bool implicit_help) {
    CommandOptions options;
    options.description = "Show available commands or help for one command";
    options.usage = "[command]";
    auto callback = [this, provider = std::move(provider)](Context context) -> task<> {
        std::exception_ptr failure;
        try {
            if (context.args.size() > 1) throw TooManyArguments{};
            auto request = make_help_request(context.args.empty() ? std::string_view{} : context.args.front(), true);
            std::erase_if(request.commands, [&](const auto& info) { return !provider->visible(context, info); });
            co_await provider->send(context, provider->render(context, request));
            co_return;
        } catch (...) { failure = std::current_exception(); }
        co_await provider->on_error(std::move(context), failure);
    };
    register_command(Command{std::move(name), std::move(callback), std::move(options)}, {}, implicit_help);
}

Bot& Bot::add_check(CommandCheck check) {
    if (!check) throw std::invalid_argument("Command check cannot be empty");
    checks_.push_back(std::make_shared<CommandCheck>(std::move(check)));
    return *this;
}

void Bot::clear_checks() { checks_.clear(); }

bool Bot::reset_cooldown(std::string_view command, const Context& context) {
    auto found = commands_.find(std::string(command));
    if (found == commands_.end() || !found->second->command.options.cooldown) return false;
    return found->second->buckets.erase(found->second->key(context)) != 0;
}

task<> Bot::on_command_error(Context, std::exception_ptr error) {
    std::rethrow_exception(error);
    co_return;
}

void Bot::handle_message(Message message) {
    if (!message.author.bot && message.content.starts_with(prefix_)) {
        Client::handle_message(message);
        spawn(process_commands(std::move(message)), "commands");
    } else Client::handle_message(std::move(message));
}

task<> Bot::process_commands(Message message) {
    Context context;
    context.message = std::move(message);
    std::exception_ptr failure;
    try {
        auto remaining = std::string_view(context.message.content).substr(prefix_.size());
        if (!next_argument(remaining, context.invoked_with)) co_return;
        auto found = commands_.find(context.invoked_with);
        if (found == commands_.end()) co_return;
        // Keep callback/check captures and Cog alive across suspension and removal.
        auto entry = found->second;
        context.command_name = entry->command.name;
        context.args = parse_arguments(remaining);
        const auto checks = checks_;
        for (const auto& check : checks)
            if (!(co_await (*check)(context))) throw CheckFailure{};
        for (const auto& check : entry->command.options.checks)
            if (!(co_await check(context))) throw CheckFailure{};
        entry->consume(context);
        co_await entry->command.callback(context);
        co_return;
    } catch (...) { failure = std::current_exception(); }
    co_await on_command_error(std::move(context), failure);
}

namespace checks {
CommandCheck guild_only() {
    return [](Context context) -> task<bool> { co_return context.message.guild_id.has_value(); };
}
CommandCheck dm_only() {
    return [](Context context) -> task<bool> { co_return !context.message.guild_id.has_value(); };
}
CommandCheck user(Snowflake id) {
    return [id](Context context) -> task<bool> { co_return context.message.author.id == id; };
}
} // namespace checks

} // namespace yl::discord
