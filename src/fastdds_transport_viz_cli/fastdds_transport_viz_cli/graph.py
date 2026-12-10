# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Draw a ``--json`` document as a graph in Mermaid or DOT.

Nodes in a box per host, one edge per writer node, reader node and transport. Nothing is observed
and ``transport_viz`` is not run. The names of a document are not under our control: an identifier
is never made of one, and a name is only ever written inside a quoted label, escaped for the
format.
"""
import json
import os
import sys

FORMATS = ('mermaid', 'dot')
# Mermaid refuses 500 edges or 50,000 characters unless its renderer is configured otherwise
DEFAULT_MAX_EDGES = {'mermaid': 200, 'dot': 0}

# web/style.css
COLORS = {
    'UDPv4': '#1f77b4', 'UDPv6': '#17becf', 'TCPv4': '#9467bd', 'TCPv6': '#9467bd',
    'SHM': '#2ca02c', 'DATA_SHARING': '#ff7f0e', 'NONE': '#8b949e',
}
OTHER_COLOR = COLORS['NONE']
WARNING_COLOR = '#cf222e'

# what the rmw reports for a node whose ros_discovery_info it has not received
UNKNOWN_NODE_NAME = '_NODE_NAMESPACE_UNKNOWN_/_NODE_NAME_UNKNOWN_'

_NAMED = {'\\': '\\\\', '\n': '\\n', '\t': '\\t', '\r': '\\r'}
_MERMAID_PLAIN = frozenset(
    'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 /_.,-!?')


class GraphError(Exception):
    """A message for the user."""


def _hidden(code):
    """Whether a code point is a C1 or bidirectional control, a line separator or a surrogate."""
    return (0x80 <= code <= 0x9F or 0x202A <= code <= 0x202E or 0x2066 <= code <= 0x2069
            or code in (0x200E, 0x200F, 0x061C, 0x2028, 0x2029) or 0xD800 <= code <= 0xDFFF)


def printable(text):
    """Return a text with its control characters in a visible form, as transport_viz prints it."""
    out = []
    for char in text:
        code = ord(char)
        if char in _NAMED:
            out.append(_NAMED[char])
        elif code < 0x20 or code == 0x7F:
            out.append(f'\\x{code:02x}')
        elif _hidden(code):
            out.append(f'\\u{code:04x}')
        else:
            out.append(char)
    return ''.join(out)


def _text(value):
    """Return a value of a document as a printable text, '' if it is no string."""
    return printable(value) if isinstance(value, str) else ''


def _node_name(value):
    return '' if value == UNKNOWN_NODE_NAME else _text(value)


def _dicts(value):
    return [v for v in value if isinstance(v, dict)] if isinstance(value, list) else []


def _strings(value):
    return [v for v in value if isinstance(v, str)] if isinstance(value, list) else []


def _endpoints(topic):
    return _dicts(topic.get('writers')) + _dicts(topic.get('readers'))


def _folded_buffer_companion(topic):
    """Whether every endpoint of a topic is folded into one of the parent topic (the viewer)."""
    endpoints = _endpoints(topic)
    return bool(endpoints) and all(e.get('buffer_parent_guid') for e in endpoints)


def build(document, topic=None, node=None):
    """
    Return the hosts and the edges of a document.

    The hosts are ``{host: [node name]}``; an edge is ``(writer, reader, transport)`` with
    ``writer`` and ``reader`` a ``(host, node name)``, and its value has the ``topics`` (a count),
    ``likely`` and the ``warnings``. All texts are printable. ``topic`` and ``node`` are compiled
    regular expressions: only the pairs of matching topics, and of a matching writer or reader
    node.
    """
    topics = _dicts(document.get('topics'))
    # a service endpoint has no node name: it is of the node of its participant, as in the viewer
    node_of_participant = {}
    by_guid = {}
    for entry in topics:
        for endpoint in _endpoints(entry):
            by_guid[_text(endpoint.get('guid'))] = endpoint
            name = _node_name(endpoint.get('node'))
            if name:
                node_of_participant[_text(endpoint.get('participant_guid_prefix'))] = name

    def end(pair, side):
        endpoint = by_guid.get(_text(pair.get(f'{side}_guid')) or None)
        host = _text(pair.get(f'{side}_host'))
        if endpoint is None:
            return host or '?', _node_name(pair.get(f'{side}_node')) or '?'
        prefix = _text(endpoint.get('participant_guid_prefix'))
        name = (_node_name(endpoint.get('node')) or node_of_participant.get(prefix)
                or f'participant {prefix}')
        return _text(endpoint.get('host')) or _text(endpoint.get('host_id')) or host or '?', name

    edges = {}
    for index, entry in enumerate(topics):
        if _folded_buffer_companion(entry):       # <topic>/_buf_cpu: its pairs are the parent's
            continue
        if topic and not topic.search(_text(entry.get('topic'))):
            continue
        for pair in _dicts(entry.get('pairs')):
            writer, reader = end(pair, 'writer'), end(pair, 'reader')
            if node and not node.search(writer[1]) and not node.search(reader[1]):
                continue
            edge = edges.setdefault(
                (writer, reader, _text(pair.get('transport')) or '?'),
                {'topics': set(), 'likely': False, 'warnings': set()})
            edge['topics'].add(index)
            edge['likely'] |= pair.get('confidence') == 'likely'
            edge['warnings'].update(printable(code) for code in _strings(pair.get('warnings')))
    hosts = {}
    for writer, reader, _ in edges:
        for host, name in (writer, reader):
            hosts.setdefault(host, set()).add(name)
    return (
        {host: sorted(hosts[host]) for host in sorted(hosts)},
        {key: {**edges[key], 'topics': len(edges[key]['topics'])} for key in sorted(edges)})


def _label_lines(transport, edge):
    count = edge['topics']
    likely = '?' if edge['likely'] else ''
    lines = [f"{transport}{likely}, {count} topic{'' if count == 1 else 's'}"]
    if edge['warnings']:
        lines.append('! ' + ', '.join(sorted(edge['warnings'])))
    return lines


def _ids(hosts):
    return {(host, name): f'n{i}' for i, (host, name) in enumerate(
        (host, name) for host, names in hosts.items() for name in names)}


def mermaid_text(text):
    """Return a printable text for inside a quoted Mermaid label."""
    return ''.join(c if c in _MERMAID_PLAIN or ord(c) > 0x7F else f'#{ord(c)};' for c in text)


def dot_text(text):
    """Return a printable text for inside a double-quoted DOT string."""
    # Graphviz reads \N, \l and others in a label, and an entity such as &lt;
    return text.replace('\\', '\\\\').replace('"', '\\"').replace('&', '&amp;')


def to_mermaid(hosts, edges):
    """Return a Mermaid flowchart."""
    ids = _ids(hosts)
    out = ['flowchart LR']
    for i, (host, names) in enumerate(hosts.items()):
        out.append(f'    subgraph h{i}["{mermaid_text(host)}"]')
        out += [f'        {ids[host, name]}["{mermaid_text(name)}"]' for name in names]
        out.append('    end')
    styles = []
    for i, ((writer, reader, transport), edge) in enumerate(edges.items()):
        label = '<br/>'.join(map(mermaid_text, _label_lines(transport, edge)))
        arrow = '-.->' if edge['warnings'] else '-->'
        out.append(f'    {ids[writer]} {arrow}|"{label}"| {ids[reader]}')
        style = f'    linkStyle {i} stroke:{COLORS.get(transport, OTHER_COLOR)}'
        styles.append(style + (f',color:{WARNING_COLOR}' if edge['warnings'] else ''))
    return '\n'.join(out + styles) + '\n'


def to_dot(hosts, edges):
    """Return a DOT digraph."""
    ids = _ids(hosts)
    out = ['digraph transport {', '    rankdir=LR;', '    node [shape=box, style=rounded];']
    for i, (host, names) in enumerate(hosts.items()):
        out.append(f'    subgraph cluster_h{i} {{')
        out.append(f'        label="{dot_text(host)}";')
        out += [f'        {ids[host, name]} [label="{dot_text(name)}"];' for name in names]
        out.append('    }')
    for (writer, reader, transport), edge in edges.items():
        label = '\\n'.join(map(dot_text, _label_lines(transport, edge)))
        attributes = f'label="{label}", color="{COLORS.get(transport, OTHER_COLOR)}"'
        if edge['warnings']:
            attributes += f', fontcolor="{WARNING_COLOR}", style=dashed'
        out.append(f'    {ids[writer]} -> {ids[reader]} [{attributes}];')
    return '\n'.join(out + ['}']) + '\n'


def convert(document, fmt, topic=None, node=None, max_edges=None):
    """Return the graph of a document as a text; GraphError if there is none to give."""
    if (not isinstance(document, dict) or document.get('schema_version') != 1
            or not isinstance(document.get('topics'), list)):
        raise GraphError('not a document of --json')
    hosts, edges = build(document, topic, node)
    if not edges:
        filtered = ' that --topic and --node leave' if topic or node else ''
        raise GraphError(f'no pair{filtered} in the document, so no graph')
    limit = DEFAULT_MAX_EDGES[fmt] if max_edges is None else max_edges
    if limit and len(edges) > limit:
        other = ', use --format dot' if fmt == 'mermaid' else ''
        raise GraphError(
            f'{len(edges)} edges, over the limit of {limit}: narrow it with --topic or --node'
            f'{other}, or raise --max-edges')
    return (to_mermaid if fmt == 'mermaid' else to_dot)(hosts, edges)


def _say(message):
    print(f'ros2 transport graph: {message}', file=sys.stderr)


def _read(path):
    if path == '-':
        if sys.stdin is None:
            raise GraphError('stdin is closed')
        return sys.stdin.buffer.read()
    try:
        with open(path, 'rb') as stream:
            return stream.read()
    except OSError as error:
        raise GraphError(f'cannot read {path}: {error.strerror}')


def run(path, fmt, topic=None, node=None, max_edges=None):
    """Write the graph of a document, or of stdin for '-', and return the exit status."""
    try:
        try:
            document = json.loads(_read(path))
        except (ValueError, RecursionError) as error:      # no JSON, or no UTF-8
            raise GraphError(f"{'the input' if path == '-' else path} is not JSON: {error}")
        text = convert(document, fmt, topic, node, max_edges)
    except GraphError as error:
        _say(error)
        return 1
    try:
        sys.stdout.buffer.write(text.encode('utf-8'))
        sys.stdout.flush()
    except BrokenPipeError:
        # the reader left, e.g. head: nothing is flushed again when Python exits
        try:
            os.dup2(os.open(os.devnull, os.O_WRONLY), sys.stdout.fileno())
        except (OSError, ValueError):
            pass
        return 1
    return 0
