"""NEPO & CO. Server-owned characters, companies, chairs and daily rewards."""

from __future__ import annotations

import re
import secrets
import time
from datetime import datetime, timedelta, timezone

from backend.app.games.plugin_api import GameRuleError, PersistentSession

from .motion import SPAWNS, busy, current_cell, manhattan, move, placed, point

LOOK = {"hair": 5, "dye": 6, "skin": 6, "coat": 4, "cloth": 6}
WHEEL = (1, 1, 2, 2, 3, 5, 10, 20)
BEIJING = timezone(timedelta(hours=8))


def now_ms():
    return time.time_ns() // 1_000_000


def today(now):
    return datetime.fromtimestamp(now / 1000, BEIJING).date().isoformat()


def text(payload, field):
    value = payload.get(field)
    if not isinstance(value, str) or not value.strip() or len(value) > 64:
        raise GameRuleError("请检查输入的内容。")
    return " ".join(value.split())


def invite(payload):
    code = text(payload, "code").upper()
    if not re.fullmatch("[A-Z0-9]{6}", code):
        raise GameRuleError("请输入 6 位字母或数字。")
    return code


def character(look):
    if not isinstance(look, dict) or look.keys() != LOOK.keys() or not all(
        type(look[k]) is int and 0 <= look[k] < limit for k, limit in LOOK.items()
    ):
        raise GameRuleError("请重新选择角色外观。")
    return {
        "look": look, "pos": None, "balance": 0, "cards": 0, "seen": 0,
        "check": "", "gave": "", "recipient": "", "reward": 0, "wedge": 0,
    }


def colleagues(ctx):
    for uid in ctx.group["members"]:
        if uid != ctx.me.account:
            yield ctx.member(uid)


def positions(ctx):
    return {p.account: p.data["pos"] for p in colleagues(ctx) if p.space == ctx.me.space}


def arrived(p, kind, now):
    return p and p.get("target") == kind and not busy(p, now)


def switch(ctx, action, payload, now):
    previous = ctx.me.space
    if previous and not arrived(ctx.me.data["pos"], "door", now):
        raise GameRuleError("请先走到办公室门口。")
    if action == "create":
        name = text(payload, "name")
        if len(name) > 18 or any(ord(c) < 32 for c in name):
            raise GameRuleError("公司名最多 18 个字符。")
        ctx.create(name)
    elif action == "join":
        ctx.join(invite(payload), text(payload, "id"))
    else:
        ctx.visit(text(payload, "id"))
    if ctx.me.space != previous:
        occupied = {cell for p in positions(ctx).values() for cell in (point(p), current_cell(p, now))}
        ctx.me.data["pos"] = placed(next(p for p in SPAWNS if p not in occupied), now)


def give(ctx, recipient, now):
    me = ctx.me.data
    if me["gave"] == today(now):
        raise GameRuleError("今天已经送出过了。")
    if recipient == ctx.me.account:
        raise GameRuleError("请选择一名同事。")
    target = ctx.member(recipient)
    p, q = me["pos"], target.data["pos"]
    at_peer = (
        arrived(p, "peer", now) and p["peer"] == recipient and target.space == ctx.me.space
        and not busy(q, now) and manhattan(point(p), point(q)) == 1
    )
    if not at_peer and not arrived(p, "board", now):
        raise GameRuleError("请走近同事或通过公告板送卡。")
    me.update(gave=today(now), recipient=recipient, recipientName=target.name)
    target.data["cards"] += 1
    ctx.save(target)


class Office:
    key = "plugin-nepoco"
    name = "全员关系户"
    min_players = 1
    max_players = 4

    def command(self, ctx: PersistentSession, action: str, payload: dict):
        me = ctx.me.data
        now = now_ms()
        result = None
        if action == "character":
            if me:
                raise GameRuleError("已创建角色。")
            ctx.me.data = character(payload.get("look"))
        elif not me:
            raise GameRuleError("请先创建角色。")
        elif action == "preview":
            return ctx.preview(invite(payload))
        elif action in ("create", "join", "visit"):
            switch(ctx, action, payload, now)
        elif not ctx.me.space:
            raise GameRuleError("请先加入公司。")
        elif action == "rotate":
            ctx.rotate()
        elif action == "move":
            me["pos"] = move(me["pos"], positions(ctx), payload, now, ctx.online)
        elif action == "check":
            if not arrived(me["pos"], "calendar", now):
                raise GameRuleError("请先走到日历前。")
            if me["check"] == today(now):
                raise GameRuleError("今天已经领过了。")
            wedge = secrets.randbelow(len(WHEEL))
            me.update(wedge=wedge, check=today(now), reward=WHEEL[wedge], balance=me["balance"] + WHEEL[wedge])
        elif action == "give":
            give(ctx, text(payload, "uid"), now)
        elif action == "read":
            result = me["cards"] - me["seen"]
            if not result:
                return 0
            me["seen"] = me["cards"]
        else:
            raise GameRuleError("未知操作。")
        ctx.save(ctx.me)
        return result

    def snapshot(self, ctx: PersistentSession) -> dict:
        actor = ctx.me
        me = {**actor.data, "name": actor.name, "last": actor.space, "online": True}
        me["unread"] = me.get("cards", 0) - me.pop("seen", 0)
        users = {actor.account: me}
        if actor.space:
            for player in colleagues(ctx):
                present = player.space == actor.space
                users[player.account] = {
                    "name": player.name, "look": player.data["look"], "cards": player.data["cards"],
                    "last": actor.space if present else None, "pos": player.data["pos"] if present else None,
                    "online": present and player.account in ctx.online,
                }
        return {"current": actor.account, "users": users, "companies": ctx.spaces, "wheel": WHEEL}


def create_engine():
    return Office()
