.pragma library

// A compact row wraps a balanced stretch of keyboard events only.
// Never hide a pointer, a wait or a cross-section hold inside a chord.
function groups(steps, compact) {
    const result = [];
    for (let i = 0; i < steps.length; ++i) {
        const row = steps[i];
        const group = {start:i, end:i, row, keys:[]};
        result.push(group);
        if (!compact || row.edge !== "down" || !row.action.startsWith("key:"))
            continue;
        const held = [];
        const keys = [];
        for (let j = i; j < steps.length; ++j) {
            const item = steps[j];
            if (!item.edge || !item.action.startsWith("key:"))
                break;
            const at = held.indexOf(item.action);
            if (item.edge === "down" && at < 0) {
                held.push(item.action);
                keys.push(item.action);
            } else if (item.edge === "up" && at >= 0) {
                held.splice(at, 1);
            } else {
                break;
            }
            if (!held.length) {
                group.keys = keys;
                group.end = i = j;
                break;
            }
        }
    }
    return result;
}

// Preserve the original pause after the final release. Modifiers go
// down in the same order as the chord and lift in reverse.
function split(row) {
    const modifiers = {Ctrl:"key:LCTRL", Alt:"key:LALT", Shift:"key:LSHIFT", Super:"key:LGUI"};
    const codes = row.action.startsWith("chord:")
        ? row.action.slice(6).split("+").map(name => "key:" + name)
        : row.action.split("+").map(name => modifiers[name] ?? name);
    const downs = codes.map(action => ({action, edge:"down", hold:0, pause:1}));
    const ups = codes.reverse().map(action => ({action, edge:"up", hold:0, pause:1}));
    downs[downs.length - 1].pause = row.hold;
    ups[ups.length - 1].pause = row.pause;
    return downs.concat(ups);
}

// Selections use event indices. Only projection to visible rows depends
// on the current grouping. A folded row is always edited as a whole.
function span(first, last = first) {
    const rows = [];
    for (let i = Math.min(first, last); i >= 0 && i <= Math.max(first, last); ++i)
        rows.push(i);
    return {rows, anchor:first, head:last};
}

function projection(groups, selection) {
    const marks = new Set(selection.rows);
    const visible = [], events = [];
    let cursor = -1;
    for (let i = 0; i < groups.length; ++i) {
        const {start, end} = groups[i];
        if (selection.head >= start && selection.head <= end)
            cursor = i;
        for (let j = start; j <= end; ++j) {
            if (!marks.has(j))
                continue;
            visible.push(i);
            for (let k = start; k <= end; ++k)
                events.push(k);
            break;
        }
    }
    return {groups, visible, events, cursor};
}

function select(groups, selection, projected, at, extend, toggle) {
    const group = groups[at];
    if (!group)
        return span(-1);
    const anchor = selection.anchor;
    if (extend && anchor >= 0) {
        const from = groups.find(g => anchor >= g.start && anchor <= g.end);
        if (from) {
            const range = from.start <= group.start ? span(from.start, group.end) : span(from.end, group.start);
            if (toggle)
                range.rows = Array.from(new Set(projected.events.concat(range.rows)));
            return range;
        }
    }
    const one = span(group.start, group.end);
    if (!toggle)
        return one;
    if (!projected.visible.includes(at))
        return {rows:projected.events.concat(one.rows), anchor:one.anchor, head:one.head};
    const rows = projected.events.filter(j => j < group.start || j > group.end);
    const cursor = rows[rows.length - 1] ?? -1;
    return {rows, anchor:cursor, head:cursor};
}

function stepCost(row) {
    return row.action === "mouse:double" ? 2 : (row.ticks ?? 1);
}

function cost(steps) {
    return steps.reduce((n, row) => n + stepCost(row), 0);
}

// Shift every selected run past one unselected neighbour. Disjoint
// ranges stay disjoint, including when the outer range hits a boundary.
function shift(steps, groups, visible, direction) {
    const order = groups.map((g, i) => ({group:g, picked:visible.includes(i)}));
    for (let i = direction < 0 ? 1 : order.length - 2; i >= 0 && i < order.length; i -= direction) {
        const other = i + direction;
        if (order[i].picked && !order[other].picked) {
            const entry = order[i];
            order[i] = order[other];
            order[other] = entry;
        }
    }
    const result = [], rows = [];
    for (const {group, picked} of order) {
        for (let i = group.start; i <= group.end; ++i) {
            if (picked)
                rows.push(result.length);
            result.push(steps[i]);
        }
    }
    return {steps:result, selection:{rows, anchor:rows[0], head:rows[direction < 0 ? 0 : rows.length - 1]}};
}
