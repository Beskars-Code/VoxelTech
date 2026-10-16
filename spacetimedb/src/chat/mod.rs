//! Chat: messages everyone sees, and private replies to the player who ran a
//! command. A line starting with `/` is a command (see `commands/`).

mod commands;

use spacetimedb::{Identity, ReducerContext, Table, Timestamp, ViewContext};

use crate::players::name_of;

/// The longest line a player can send.
const LONGEST_LINE: usize = 256;
/// Messages kept for everyone; older ones are deleted.
const MOST_MESSAGES: u64 = 200;
/// Replies kept per player.
const MOST_REPLIES: usize = 50;

#[spacetimedb::table(accessor = chat_message, public)]
pub struct ChatMessage {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    pub sender: Identity,
    /// The sender's name when they sent it.
    pub sender_name: String,
    pub text: String,
    pub sent_at: Timestamp,
}

/// A reply to one player, such as a command's result. Private: each player
/// reads only their own through the `my_chat_reply` view.
#[spacetimedb::table(accessor = chat_reply)]
pub struct ChatReply {
    #[primary_key]
    #[auto_inc]
    pub id: u64,
    #[index(btree)]
    pub recipient: Identity,
    pub text: String,
    /// True when it explains why something was refused.
    pub refused: bool,
    pub sent_at: Timestamp,
}

/// The replies sent to whoever is asking.
#[spacetimedb::view(accessor = my_chat_reply, public)]
fn my_chat_reply(ctx: &ViewContext) -> Vec<ChatReply> {
    ctx.db.chat_reply().recipient().filter(ctx.sender()).collect()
}

/// Sends a chat line: a message to everyone, or a command when it starts with `/`.
/// A refused command still succeeds as a call: its reason is the reply.
#[spacetimedb::reducer]
pub fn send_chat(ctx: &ReducerContext, text: String) -> Result<(), String> {
    let line = text.trim();
    if line.is_empty() {
        return Err("say something first".to_string());
    }
    if line.chars().count() > LONGEST_LINE {
        return Err(format!("a chat line holds at most {LONGEST_LINE} characters"));
    }
    if line.chars().any(char::is_control) {
        return Err("a chat line is one line of text".to_string());
    }
    if let Some(command) = line.strip_prefix('/') {
        match commands::run(ctx, command) {
            Ok(answer) => reply(ctx, ctx.sender(), answer, false),
            Err(reason) => reply(ctx, ctx.sender(), reason, true),
        }
        return Ok(());
    }
    let sender_name = name_of(ctx, ctx.sender());
    ctx.db.chat_message().insert(ChatMessage { id: 0, sender: ctx.sender(), sender_name, text: line.to_string(), sent_at: ctx.timestamp });
    forget_old_messages(ctx);
    Ok(())
}

/// Tells one player something only they see.
pub fn reply(ctx: &ReducerContext, recipient: Identity, text: String, refused: bool) {
    ctx.db.chat_reply().insert(ChatReply { id: 0, recipient, text, refused, sent_at: ctx.timestamp });
    let mut ids: Vec<u64> = ctx.db.chat_reply().recipient().filter(recipient).map(|row| row.id).collect();
    if ids.len() > MOST_REPLIES {
        ids.sort_unstable();
        for id in &ids[..ids.len() - MOST_REPLIES] {
            ctx.db.chat_reply().id().delete(id);
        }
    }
}

fn forget_old_messages(ctx: &ReducerContext) {
    if ctx.db.chat_message().count() <= MOST_MESSAGES {
        return;
    }
    let mut ids: Vec<u64> = ctx.db.chat_message().iter().map(|row| row.id).collect();
    ids.sort_unstable();
    let extra = ids.len() - MOST_MESSAGES as usize;
    for id in &ids[..extra] {
        ctx.db.chat_message().id().delete(id);
    }
}
