#include "mcp.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "cond.h"
#include "json.h"
#include "logbook.h"
#include "scenario.h"

#define SERVER_NAME "carside"
#define SERVER_VERSION "0.1.0"

static const char *const versions[] = {"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"};

/* ---- the tools ---- */

#define READ_ONLY ",\"annotations\":{\"readOnlyHint\":true,\"openWorldHint\":false}"
#define ASKS ",\"annotations\":{\"readOnlyHint\":false,\"destructiveHint\":false,\"openWorldHint\":false},\"_meta\":{\"anthropic/requiresUserInteraction\":true}"

typedef struct {
    const char *name;
    const char *json; /* the rest of the tool's object, after the name */
} tool;

static const tool tools[] = {
    {"car_status",
     "\"description\":\"The car as a butler would sum it up: parked or driving, locks, windows, doors, charge and range, charging, "
     "climate, tyres, odometer and service, and the latest report of a standing order. Then every signal's value as JSON, "
     "under its COVESA VSS name.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}" READ_ONLY},
    {"car_signals",
     "\"description\":\"Signals whose VSS name holds a word (tire, door, charg, temperature), with value, unit and how long ago "
     "it was seen. Without a word: all of them.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"match\":{\"type\":"
     "\"string\",\"description\":\"part of a VSS name, any case\"}}}" READ_ONLY},
    {"car_order_add",
     "\"description\":\"Leaves a standing order with the car: the car checks the condition itself on every change and reports "
     "once when it becomes true (then not again for `quiet`, or never again with `once`). Reports come in car_events and the "
     "resource car://events. Condition: comparisons of VSS signals (== != < <= > >=) with numbers, true/false or words, joined "
     "by and, or, not, brackets; `for 10m` at the end asks that it hold that long. SelectedGear also takes Park, Drive, Reverse, "
     "Neutral. Example: Vehicle.Cabin.Door.Row1.DriverSide.IsLocked == false and Vehicle.Powertrain.Transmission.SelectedGear == "
     "Park for 10m. A name used again replaces that order.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"name\":{"
     "\"type\":\"string\",\"description\":\"letters, digits, - and _\"},\"when\":{\"type\":\"string\"},\"say\":{\"type\":"
     "\"string\",\"description\":\"what the report says, for the person\"},\"quiet\":{\"type\":\"string\",\"description\":"
     "\"how long it keeps quiet after reporting: 30m, 2h, 1d (default 1h)\"},\"once\":{\"type\":\"boolean\"}},\"required\":"
     "[\"name\",\"when\",\"say\"]}" ",\"annotations\":{\"readOnlyHint\":false,\"destructiveHint\":false,\"idempotentHint\":true,\"openWorldHint\":false}"},
    {"car_orders", "\"description\":\"The standing orders, whether each holds now, and how often each has reported.\","
                   "\"inputSchema\":{\"type\":\"object\",\"properties\":{}}" READ_ONLY},
    {"car_order_remove",
     "\"description\":\"Removes a standing order by name.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"name\":{"
     "\"type\":\"string\"}},\"required\":[\"name\"]}" ",\"annotations\":{\"readOnlyHint\":false,\"destructiveHint\":true,\"openWorldHint\":false}"},
    {"car_events",
     "\"description\":\"Reports of standing orders, oldest first: those after number `after`, or the last ones. Each has its "
     "number, time, order, text and the values that made it true.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{"
     "\"after\":{\"type\":\"integer\",\"minimum\":0},\"limit\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":100}}}" READ_ONLY},
    {"car_wait",
     "\"description\":\"Waits until a condition holds (the language of car_order_add), at most timeout_s seconds (default 60, "
     "at most 600). Answers whether it held.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"when\":{\"type\":"
     "\"string\"},\"timeout_s\":{\"type\":\"number\",\"minimum\":1,\"maximum\":600}},\"required\":[\"when\"]}" READ_ONLY},
    {"car_logbook",
     "\"description\":\"The logbook kept on the car, newest first: trips (start, end, km, top speed, charge used), charging "
     "sessions, reports of standing orders, and commands the car was given.\",\"inputSchema\":{\"type\":\"object\","
     "\"properties\":{\"kind\":{\"type\":\"string\",\"enum\":[\"trip\",\"charging\",\"event\",\"command\"]},\"since\":{"
     "\"type\":\"string\",\"description\":\"an ISO time, 2026-12-04T06:00:00Z\"},\"limit\":{\"type\":\"integer\",\"minimum\":1,"
     "\"maximum\":100}}}" READ_ONLY},
    {"car_lock",
     "\"description\":\"Locks the doors and the trunk. Only when the car is parked; the person is asked every time.\","
     "\"inputSchema\":{\"type\":\"object\",\"properties\":{}}" ASKS},
    {"car_windows_close",
     "\"description\":\"Closes all windows. Only when the car is parked; the person is asked every time.\",\"inputSchema\":{"
     "\"type\":\"object\",\"properties\":{}}" ASKS},
    {"car_climate",
     "\"description\":\"Climate on (warming or cooling the cabin to `temperature`, 16 to 28 °C) or off. Only when the car is "
     "parked; the person is asked every time.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"on\":{\"type\":"
     "\"boolean\"},\"temperature\":{\"type\":\"number\",\"minimum\":16,\"maximum\":28}},\"required\":[\"on\"]}" ASKS},
    {"car_charging",
     "\"description\":\"Starts or stops charging, and sets the charge limit (50 to 100 %). Only when the car is parked and, to "
     "start, plugged in; the person is asked every time.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"on\":{"
     "\"type\":\"boolean\"},\"limit\":{\"type\":\"number\",\"minimum\":50,\"maximum\":100}},\"required\":[\"on\"]}" ASKS},
    {"car_unlock",
     "\"description\":\"Unlocks the doors and the trunk. Only when the car is parked; the person is asked every time.\","
     "\"inputSchema\":{\"type\":\"object\",\"properties\":{}}" ASKS},
};

void cs_mcp_init(cs_mcp *m, cs_link *link) {
    memset(m, 0, sizeof *m);
    m->link = link;
    m->told_event = link->last_event(link);
}

/* ---- writing answers ---- */

static void id_json(cs_buf *out, const cs_jnode *id) {
    if (!id) cs_buf_puts(out, "null");
    else if (id->type == CS_J_NUM) cs_buf_number(out, id->num);
    else if (id->type == CS_J_STR) cs_json_str(out, id->str);
    else cs_buf_puts(out, "null");
}

static void result_start(cs_buf *out, const cs_jnode *id) {
    cs_buf_puts(out, "{\"jsonrpc\":\"2.0\",\"id\":");
    id_json(out, id);
    cs_buf_puts(out, ",\"result\":");
}

static void error(cs_buf *out, const cs_jnode *id, int code, const char *msg) {
    cs_buf_puts(out, "{\"jsonrpc\":\"2.0\",\"id\":");
    id_json(out, id);
    cs_buf_printf(out, ",\"error\":{\"code\":%d,\"message\":", code);
    cs_json_str(out, msg);
    cs_buf_puts(out, "}}\n");
}

/* a tool's answer: the text, then the values as JSON when there are any */
static void tool_result(cs_buf *out, const cs_jnode *id, const char *text, const char *json, bool is_error) {
    result_start(out, id);
    cs_buf_puts(out, "{\"content\":[{\"type\":\"text\",\"text\":");
    cs_json_str(out, text);
    cs_buf_puts(out, "}");
    if (json && json[0]) {
        cs_buf_puts(out, ",{\"type\":\"text\",\"text\":");
        cs_json_str(out, json);
        cs_buf_puts(out, "}");
    }
    cs_buf_printf(out, "],\"isError\":%s}}\n", is_error ? "true" : "false");
}

/* ---- the methods ---- */

static void initialize(cs_mcp *m, const cs_jnode *id, const cs_jnode *params) {
    (void)id;
    const cs_jnode *info = cs_json_get(params, "clientInfo");
    const char *client;
    if (cs_json_str_of(info, "name", &client)) snprintf(m->client, sizeof m->client, "%s", client);
}

static void tools_list(cs_mcp *m, const cs_jnode *id, cs_buf *out) {
    result_start(out, id);
    cs_buf_puts(out, "{\"tools\":[");
    bool first = true;
    for (size_t i = 0; i < sizeof tools / sizeof tools[0]; i++) {
        if (strcmp(tools[i].name, "car_unlock") == 0 && !m->link->unlock) continue;
        cs_buf_printf(out, "%s{\"name\":\"%s\",%s}", first ? "" : ",", tools[i].name, tools[i].json);
        first = false;
    }
    cs_buf_puts(out, "]}}\n");
}

static int limit_of(const cs_jnode *args, int dflt, int max) {
    double v;
    if (!cs_json_num_of(args, "limit", &v)) return dflt;
    if (v < 1) return 1;
    return v > max ? max : (int)v;
}

static void act(cs_mcp *m, const cs_jnode *id, cs_act_kind kind, bool on, double value, const char *label, cs_buf *out) {
    char answer[300];
    int r = m->link->act(m->link, kind, on, value, label, answer, sizeof answer);
    tool_result(out, id, answer, NULL, r != 0);
}

static void tools_call(cs_mcp *m, const cs_jnode *id, const cs_jnode *params, cs_buf *out) {
    const char *name;
    if (!cs_json_str_of(params, "name", &name)) {
        error(out, id, -32602, "tools/call needs a name");
        return;
    }
    const cs_jnode *args = cs_json_get(params, "arguments");
    cs_link *l = m->link;
    cs_buf t = {0}, j = {0};
    char why[300];
    if (strcmp(name, "car_status") == 0) {
        l->status(l, &t, &j);
        tool_result(out, id, cs_buf_str(&t), cs_buf_str(&j), false);
    } else if (strcmp(name, "car_signals") == 0) {
        const char *match = "";
        cs_json_str_of(args, "match", &match);
        l->signals(l, match, &t, &j);
        tool_result(out, id, cs_buf_str(&t), cs_buf_str(&j), false);
    } else if (strcmp(name, "car_order_add") == 0) {
        const char *oname, *when, *say, *quiet_text;
        double quiet = 3600;
        bool once = false;
        if (!cs_json_str_of(args, "name", &oname) || !cs_json_str_of(args, "when", &when) || !cs_json_str_of(args, "say", &say)) {
            tool_result(out, id, "car_order_add needs name, when and say.", NULL, true);
        } else if (cs_json_str_of(args, "quiet", &quiet_text) && !cs_duration(quiet_text, strlen(quiet_text), &quiet)) {
            tool_result(out, id, "quiet is a duration: 30m, 2h, 1d.", NULL, true);
        } else {
            double qn;
            if (cs_json_num_of(args, "quiet", &qn)) quiet = qn;
            cs_json_bool_of(args, "once", &once);
            if (l->order_add(l, oname, when, say, quiet, once, why, sizeof why) != 0) {
                cs_buf_printf(&t, "Not added: %s.", why);
                tool_result(out, id, cs_buf_str(&t), NULL, true);
            } else {
                cs_buf_printf(&t, "Standing order %s added. The car checks it on every change and reports once when it becomes true.", oname);
                tool_result(out, id, cs_buf_str(&t), NULL, false);
            }
        }
    } else if (strcmp(name, "car_orders") == 0) {
        l->orders(l, &t, &j);
        tool_result(out, id, cs_buf_str(&t), cs_buf_str(&j), false);
    } else if (strcmp(name, "car_order_remove") == 0) {
        const char *oname;
        if (!cs_json_str_of(args, "name", &oname)) tool_result(out, id, "car_order_remove needs a name.", NULL, true);
        else if (l->order_remove(l, oname)) {
            cs_buf_printf(&t, "Standing order %s removed.", oname);
            tool_result(out, id, cs_buf_str(&t), NULL, false);
        } else {
            cs_buf_printf(&t, "No standing order %s.", oname);
            tool_result(out, id, cs_buf_str(&t), NULL, true);
        }
    } else if (strcmp(name, "car_events") == 0) {
        double after = 0;
        cs_json_num_of(args, "after", &after);
        l->events(l, after > 0 ? (uint64_t)after : 0, limit_of(args, 20, 100), &t, &j);
        tool_result(out, id, cs_buf_str(&t), cs_buf_str(&j), false);
    } else if (strcmp(name, "car_wait") == 0) {
        const char *when;
        double timeout = 60;
        cs_json_num_of(args, "timeout_s", &timeout);
        if (timeout < 1) timeout = 1;
        if (timeout > 600) timeout = 600;
        if (!cs_json_str_of(args, "when", &when)) tool_result(out, id, "car_wait needs when.", NULL, true);
        else {
            char answer[300];
            int r = l->wait(l, when, timeout, answer, sizeof answer);
            tool_result(out, id, answer, NULL, r < 0);
        }
    } else if (strcmp(name, "car_logbook") == 0) {
        const char *kind = "", *since_text;
        double since = 0;
        cs_json_str_of(args, "kind", &kind);
        if (cs_json_str_of(args, "since", &since_text) && !cs_parse_iso(since_text, &since)) {
            tool_result(out, id, "since is an ISO time: 2026-12-04T06:00:00Z.", NULL, true);
        } else {
            l->logbook(l, kind, since, limit_of(args, 20, 100), &t, &j);
            tool_result(out, id, cs_buf_str(&t), cs_buf_str(&j), false);
        }
    } else if (strcmp(name, "car_lock") == 0) {
        act(m, id, CS_ACT_LOCK, true, 0, "lock", out);
    } else if (strcmp(name, "car_unlock") == 0 && l->unlock) {
        act(m, id, CS_ACT_UNLOCK, true, 0, "unlock", out);
    } else if (strcmp(name, "car_windows_close") == 0) {
        act(m, id, CS_ACT_CLOSE_WINDOWS, true, 0, "close windows", out);
    } else if (strcmp(name, "car_climate") == 0) {
        bool on;
        double temp = 21;
        if (!cs_json_bool_of(args, "on", &on)) tool_result(out, id, "car_climate needs on (true or false).", NULL, true);
        else {
            cs_json_num_of(args, "temperature", &temp);
            if (on && (temp < 16 || temp > 28)) tool_result(out, id, "The temperature is 16 to 28 °C.", NULL, true);
            else act(m, id, CS_ACT_CLIMATE, on, temp, on ? "climate on" : "climate off", out);
        }
    } else if (strcmp(name, "car_charging") == 0) {
        bool on;
        double lim;
        if (!cs_json_bool_of(args, "on", &on)) tool_result(out, id, "car_charging needs on (true or false).", NULL, true);
        else if (cs_json_num_of(args, "limit", &lim) && (lim < 50 || lim > 100)) {
            tool_result(out, id, "The charge limit is 50 to 100 %.", NULL, true);
        } else {
            char first[300] = "";
            int r = 0;
            if (cs_json_num_of(args, "limit", &lim)) r = l->act(l, CS_ACT_CHARGE_LIMIT, true, lim, "charge limit", first, sizeof first);
            if (r != 0) tool_result(out, id, first, NULL, true);
            else {
                char second[300];
                r = l->act(l, CS_ACT_CHARGING, on, 0, on ? "charging on" : "charging off", second, sizeof second);
                cs_buf_printf(&t, "%s%s%s", first, first[0] ? " " : "", second);
                tool_result(out, id, cs_buf_str(&t), NULL, r != 0);
            }
        }
    } else {
        cs_buf_printf(&t, "No tool %s.", name);
        error(out, id, -32602, cs_buf_str(&t));
    }
    cs_buf_free(&t);
    cs_buf_free(&j);
}

static void resources_list(const cs_jnode *id, cs_buf *out) {
    result_start(out, id);
    cs_buf_puts(out,
                "{\"resources\":[{\"uri\":\"car://status\",\"name\":\"status\",\"title\":\"The car now\",\"mimeType\":\"text/plain\"},"
                "{\"uri\":\"car://events\",\"name\":\"events\",\"title\":\"Reports of standing orders\",\"description\":\"The last 20 "
                "reports, newest last; it changes when an order reports.\",\"mimeType\":\"application/json\"}]}}\n");
}

static void resources_read(cs_mcp *m, const cs_jnode *id, const cs_jnode *params, cs_buf *out) {
    const char *uri;
    if (!cs_json_str_of(params, "uri", &uri)) {
        error(out, id, -32602, "resources/read needs a uri");
        return;
    }
    cs_buf t = {0}, j = {0};
    if (strcmp(uri, "car://status") == 0) {
        m->link->status(m->link, &t, &j);
        result_start(out, id);
        cs_buf_puts(out, "{\"contents\":[{\"uri\":\"car://status\",\"mimeType\":\"text/plain\",\"text\":");
        cs_json_str(out, cs_buf_str(&t));
        cs_buf_puts(out, "}]}}\n");
    } else if (strcmp(uri, "car://events") == 0) {
        m->link->events(m->link, 0, 20, &t, &j);
        result_start(out, id);
        cs_buf_puts(out, "{\"contents\":[{\"uri\":\"car://events\",\"mimeType\":\"application/json\",\"text\":");
        cs_json_str(out, cs_buf_str(&j));
        cs_buf_puts(out, "}]}}\n");
    } else {
        error(out, id, -32002, "no such resource");
    }
    cs_buf_free(&t);
    cs_buf_free(&j);
}

void cs_mcp_handle(cs_mcp *m, const char *line, size_t n, cs_buf *out) {
    size_t tn = n;
    const char *text = cs_trim(line, &tn);
    if (tn == 0) return;
    cs_json js;
    if (cs_json_parse(&js, text, tn) != 0 || js.root->type != CS_J_OBJ) {
        if (js.root) cs_json_free(&js);
        error(out, NULL, -32700, "not a JSON-RPC message");
        return;
    }
    const cs_jnode *req = js.root;
    const cs_jnode *id = cs_json_get(req, "id");
    const char *method;
    const cs_jnode *params = cs_json_get(req, "params");
    if (!cs_json_str_of(req, "method", &method)) {
        /* an answer to something we never asked, or junk: nothing to say */
        cs_json_free(&js);
        return;
    }
    if (!id) {
        /* notifications: initialized, cancelled, … nothing to answer */
        if (strcmp(method, "notifications/initialized") == 0) m->initialized = true;
        cs_json_free(&js);
        return;
    }
    if (strcmp(method, "initialize") == 0) {
        initialize(m, id, params);
        const char *asked = NULL;
        const char *v = versions[1];
        if (cs_json_str_of(params, "protocolVersion", &asked))
            for (size_t i = 0; i < sizeof versions / sizeof versions[0]; i++)
                if (strcmp(asked, versions[i]) == 0) v = versions[i];
        result_start(out, id);
        cs_buf_printf(out,
                      "{\"protocolVersion\":\"%s\",\"capabilities\":{\"tools\":{},\"resources\":{\"subscribe\":true}},"
                      "\"serverInfo\":{\"name\":\"" SERVER_NAME "\",\"version\":\"" SERVER_VERSION "\"},\"instructions\":",
                      v);
        cs_json_str(out, "The car's side of a household butler. Read the car with car_status; leave standing orders with "
                         "car_order_add (the car checks them itself and reports through car_events and car://events); the "
                         "acts (lock, windows, climate, charging) work only on a parked car and are asked of the person every time.");
        cs_buf_puts(out, "}}\n");
    } else if (strcmp(method, "ping") == 0) {
        result_start(out, id);
        cs_buf_puts(out, "{}}\n");
    } else if (strcmp(method, "tools/list") == 0) {
        tools_list(m, id, out);
    } else if (strcmp(method, "tools/call") == 0) {
        tools_call(m, id, params, out);
    } else if (strcmp(method, "resources/list") == 0) {
        resources_list(id, out);
    } else if (strcmp(method, "resources/templates/list") == 0) {
        result_start(out, id);
        cs_buf_puts(out, "{\"resourceTemplates\":[]}}\n");
    } else if (strcmp(method, "resources/read") == 0) {
        resources_read(m, id, params, out);
    } else if (strcmp(method, "resources/subscribe") == 0 || strcmp(method, "resources/unsubscribe") == 0) {
        const char *uri = "";
        cs_json_str_of(params, "uri", &uri);
        if (strcmp(uri, "car://events") == 0) {
            m->subscribed_events = strcmp(method, "resources/subscribe") == 0;
            m->told_event = m->link->last_event(m->link);
        }
        result_start(out, id);
        cs_buf_puts(out, "{}}\n");
    } else {
        char msg[120];
        snprintf(msg, sizeof msg, "no method %s", method);
        error(out, id, -32601, msg);
    }
    cs_json_free(&js);
}

void cs_mcp_poll(cs_mcp *m, cs_buf *out) {
    uint64_t last = m->link->last_event(m->link);
    if (last == m->told_event) return;
    m->told_event = last;
    if (!m->subscribed_events) return;
    cs_buf_puts(out, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/resources/updated\",\"params\":{\"uri\":\"car://events\"}}\n");
}
