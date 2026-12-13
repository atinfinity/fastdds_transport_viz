# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
A Model Context Protocol server over stdio around the transport_viz binary (#260).

The protocol is the 2026-07-28 revision (stateless: every request carries its version in
``_meta``); clients of the revisions with the ``initialize`` handshake are answered too. The
standard library is all it needs. Every tool runs the binary and returns a summary and a page,
because the document of a big system does not fit the context of a model.
"""
import collections
import difflib
import json
import math
import os
import re
import shutil
import signal
import stat
import subprocess
import sys
import tempfile

from fastdds_transport_viz_cli.api import BINARY_NAME
from fastdds_transport_viz_cli.api import BINARY_PACKAGE
from fastdds_transport_viz_cli.api import find_binary
from fastdds_transport_viz_cli.api import rmw_error

VERSION = '2026-07-28'
# The revisions with the handshake, the newest first. Older ones have JSON-RPC batches.
LEGACY_VERSIONS = ('2025-11-25', '2025-06-18')
META_VERSION = 'io.modelcontextprotocol/protocolVersion'
META_CAPABILITIES = 'io.modelcontextprotocol/clientCapabilities'
META_SERVER = 'io.modelcontextprotocol/serverInfo'

PARSE_ERROR = -32700
INVALID_REQUEST = -32600
METHOD_NOT_FOUND = -32601
INVALID_PARAMS = -32602
INTERNAL_ERROR = -32603
UNSUPPORTED_VERSION = -32022

MAX_RESULT = 20000              # bytes of one result, which an answer carries twice
MAX_ROW = MAX_RESULT // 4        # bytes of one merged row that list_hosts names
MAX_HEAD = MAX_RESULT // 2       # bytes of what list_hosts says before the rows
MAX_TEXT = 256                  # characters of a name of the observed system
MAX_LONG_TEXT = 1000            # characters of a description or a remedy
MAX_CODE = 80                   # characters of a reason code
MAX_CODES = 40                  # codes of one pair
MAX_LOCATORS = 8                # locators of one side of a change
MAX_DOCUMENT = 64 * 1024 * 1024
MAX_SNAPSHOTS = 16
MAX_HOSTS = 50                  # hosts of a merged document that list_hosts names
MAX_WARNINGS = 20               # warnings of a merged document that list_hosts names
MAX_VIEWS = 8                   # views (and hosts that saw it) of one merged row
MAX_VIEW_CODES = 5              # codes of one view of a merged row
MAX_HOST_WARNINGS = 10          # warning codes of one host that list_hosts names
HOST_STATES = ('connected', 'stale', 'unreachable', 'incompatible')
FLAGS = ('views-disagree', 'one-sided', 'ambiguous')
CALL_SECONDS = 10               # a call that reads nothing
DOCUMENT_SECONDS = 60           # a call that reads documents: two of 64 MiB take about 25
OBSERVE_EXTRA_SECONDS = 15      # on top of the discovery timeout

INSTRUCTIONS = (
    'Which Fast DDS transport (SHM, data-sharing, UDP, TCP) each ROS 2 writer -> reader pair '
    'uses, and why. Start with doctor for the problems, or list_pairs for the pairs; explain_code'
    ' says what a reason code means. A merged document of several hosts (transport_viz_hosts '
    '--json): list_hosts shows its hosts and pairs, and list_pairs takes `host` to read the '
    'document of one host; list_hosts says head_truncated when it left hosts or warnings out '
    '(summary.hosts and warnings_total are the full counts) and marks a row that lost views, '
    'seen_by or text with truncated. list_pairs returns the path of the saved document: pass it '
    'back as `document` to read more pages without observing again, and two of them to diff. An '
    'observation takes seconds: up to 6 by default, up to 30 with stats.')


class ProtocolError(Exception):
    """Answered with a JSON-RPC error."""

    def __init__(self, code, message, data=None):
        super().__init__(message)
        self.code = code
        self.data = data


class ToolError(Exception):
    """Answered with a result whose isError is true: the model can act on it."""


# ---- input schemas ----

_REGEX = {'type': 'string', 'minLength': 1, 'maxLength': 256}
_FILTERS = {
    'topic_regex': {**_REGEX, 'description': 'only topics whose ROS name matches'},
    'node_regex': {
        **_REGEX, 'description': 'only pairs whose writer or reader node matches (full name)'},
    'all': {
        'type': 'boolean',
        'description': 'include services, actions and non-ROS DDS topics'},
}
_OBSERVE = {
    'stats': {
        'type': 'boolean',
        'description': 'also measure the transports that carried packets; the nodes must run '
                       'with FASTDDS_STATISTICS'},
    'domain': {
        'type': 'integer', 'minimum': 0, 'maximum': 232,
        'description': 'DDS domain id (default: $ROS_DOMAIN_ID or 0)'},
    'timeout_s': {
        'type': 'number', 'minimum': 0.5, 'maximum': 60,
        'description': 'max time to wait for discovery (default: 6, 30 with stats)'},
}


def _page(limit):
    return {
        'limit': {
            'type': 'integer', 'minimum': 1, 'maximum': 100,
            'description': f'rows of the page (default: {limit}; fewer when they do not fit)'},
        'offset': {
            'type': 'integer', 'minimum': 0,
            'description': 'first row (default: 0); next_offset of the previous page'},
    }


def _path(description):
    return {'type': 'string', 'minLength': 1, 'maxLength': 4096, 'description': description}


def _tool(name, title, description, properties, required=()):
    schema = {'type': 'object', 'properties': properties, 'additionalProperties': False}
    if required:
        schema['required'] = list(required)
    return {
        'name': name, 'title': title, 'description': description, 'inputSchema': schema,
        'annotations': {'readOnlyHint': True, 'openWorldHint': False}}


TOOLS = (
    _tool(
        'list_pairs', 'List writer -> reader pairs',
        'Observe the ROS 2 system (or read a saved document) and list the transport of every '
        'writer -> reader pair with the reason codes behind it: a summary and a page of pairs.',
        {**_FILTERS, **_OBSERVE,
         'document': _path(
             'read this document (from an earlier call) instead of observing; then no other '
             'argument than limit and offset (and host)'),
         'host': {
             **_REGEX,
             'description': 'a merged document of several hosts: the id of the host whose own '
                            'document is read (ids: list_hosts); needed for such a document'},
         **_page(20)}),
    _tool(
        'list_hosts', 'List the hosts of a merged document',
        'Read a merged document (transport_viz_hosts --json) and list its hosts (id, name, '
        'state, clock offset, whether the host has a document, warnings) and its merged rows '
        'with seen_by and the flags one-sided, views-disagree and ambiguous. Observes nothing. '
        'head_truncated: true when hosts or warnings were left out of the head (summary.hosts '
        'and warnings_total are the full counts); a row with truncated: true lost some of its '
        'views, seen_by or text (total and summary.pairs count all rows).',
        {'document': _path('the merged document'), **_page(20)}, ['document']),
    _tool(
        'doctor', 'Report problems',
        'Observe the ROS 2 system (or read a saved document) and report the problems grouped '
        'by reason code, errors first, with a remedy for each.',
        {**_FILTERS, **_OBSERVE,
         'document': _path(
             'report on this document instead of observing; then no stats, domain, timeout_s'),
         **_page(10)}),
    _tool(
        'explain_code', 'Explain a reason code',
        'Explain a reason code and how to fix what it reports. Observes nothing.',
        {'code': {'type': 'string', 'pattern': '^[a-z0-9-]{1,80}$'}}, ['code']),
    _tool(
        'diff', 'Compare two documents',
        'Compare two saved documents: the pairs added, changed (transport, confidence, '
        'warnings, locator, measured) and removed. Observes nothing.',
        {'before': _path('the earlier document (from list_pairs)'),
         'after': _path('the later document'),
         'key': {
             'type': 'string', 'enum': ['node', 'guid'],
             'description': 'match pairs by node names, which survives a restart (default), or '
                            'by GUID'},
         **_FILTERS, **_page(20)},
        ['before', 'after']),
)

_TYPES = {
    'string': lambda v: isinstance(v, str),
    'boolean': lambda v: isinstance(v, bool),
    'integer': lambda v: isinstance(v, int) and not isinstance(v, bool),
    'number': lambda v: isinstance(v, (int, float)) and not isinstance(v, bool),
}


def check_arguments(schema, arguments):
    """Raise ToolError unless ``arguments`` fit the input schema of a tool."""
    for name in schema.get('required', ()):
        if name not in arguments:
            raise ToolError(f"'{name}' is required")
    for name, value in arguments.items():
        prop = schema['properties'].get(name)
        if prop is None:
            raise ToolError(
                f"unknown argument '{_cut(name)}'; known: {', '.join(schema['properties'])}")
        if not _TYPES[prop['type']](value):
            raise ToolError(f"'{name}' must be of type {prop['type']}")
        if 'enum' in prop and value not in prop['enum']:
            raise ToolError(f"'{name}' must be one of {', '.join(prop['enum'])}")
        if isinstance(value, str):
            if not prop.get('minLength', 0) <= len(value) <= prop.get('maxLength', len(value)):
                raise ToolError(f"'{name}' must have 1 to {prop['maxLength']} characters")
            if 'pattern' in prop and not re.fullmatch(prop['pattern'], value):
                raise ToolError(f"'{name}' must match {prop['pattern']}")
            if '\0' in value:
                raise ToolError(f"'{name}' has a NUL character")
            if any('\ud800' <= c <= '\udfff' for c in value):
                raise ToolError(f"'{name}' has a lone surrogate")
            if value == '--ros-args':       # rclcpp looks for it in the whole command line
                raise ToolError(f"'{name}' must not be {value}")
        elif not isinstance(value, bool) and not (
                prop['minimum'] <= value <= prop.get('maximum', value)):
            limits = f"at least {prop['minimum']}"
            if 'maximum' in prop:
                limits += f" and at most {prop['maximum']}"
            raise ToolError(f"'{name}' must be {limits}")


# ---- shaping results ----

def _dumps(value):
    return json.dumps(value, separators=(',', ':'), allow_nan=False)


def _reject_constant(name):
    raise ValueError(f'{name} is not JSON')


def _finite(text):
    value = float(text)
    if math.isinf(value):
        raise ValueError(f'{_cut(text)} is out of range')
    return value


def _loads(text):
    return json.loads(text, parse_constant=_reject_constant, parse_float=_finite)


def _cut(text, limit=MAX_TEXT):
    if isinstance(text, str) and len(text) > limit:
        return text[:limit - 3] + '...'
    return text


# What a document says is checked as it is copied: it may come from an --allow-dir directory.

def _text(value, limit=MAX_TEXT):
    if value is not None and not isinstance(value, str):
        raise TypeError('a string expected')
    return _cut(value, limit)


def _number(value):
    """Return a number, a boolean or None that is short when written."""
    if value is not None and not isinstance(value, (int, float)) or (
            isinstance(value, int) and value.bit_length() > 64):
        raise TypeError('a number expected')
    return value


def _list(value):
    if not isinstance(value, list):
        raise TypeError('an array expected')
    return value


def _codes(codes, limit=MAX_CODES):
    return [_text(c, MAX_CODE) for c in _list(codes)[:limit]]


def _locator(locator):
    if locator is None:
        return None
    return {
        'kind': _text(locator['kind'], MAX_CODE), 'address': _text(locator['address']),
        'port': _number(locator['port'])}


def page(head, key, rows, arguments, default_limit):
    """Add to ``head`` as many of the rows from ``offset`` on as ``limit`` and the cap allow."""
    offset = arguments.get('offset', 0)
    wanted = rows[offset:offset + arguments.get('limit', default_limit)]
    result = {
        **head, key: [], 'total': len(rows), 'offset': offset, 'next_offset': len(rows),
        'truncated': False}
    size = len(_dumps(result))
    for row in wanted:
        size += len(_dumps(row)) + 1
        if size > MAX_RESULT and result[key]:       # one row always, or paging would not end
            result['truncated'] = True
            break
        result[key].append(row)
    end = offset + len(result[key])
    result['next_offset'] = end if end < len(rows) else None
    return result


def pair_row(topic, pair):
    """Return what list_pairs says about a pair of a document."""
    row = {
        'topic': _text(topic['topic']),
        'writer_node': _text(pair['writer_node']),
        'reader_node': _text(pair['reader_node']),
        'transport': _text(pair['transport'], MAX_CODE),
        'confidence': _text(pair['confidence'], MAX_CODE),
        'reasons': _codes(pair['reasons']),
        'warnings': _codes(pair['warnings']),
    }
    if topic.get('kind') not in (None, 'topic'):
        row['kind'] = _text(topic['kind'], MAX_CODE)
    measured = pair.get('measured')
    if measured and measured['available']:
        row['measured'] = {
            'transports': _codes(measured['transports']),
            'delivered': _number(measured.get('delivered')),
            'latency_mean_s': _number((measured.get('latency_s') or {}).get('mean')),
            'lost_packets': _number((measured.get('reliability') or {}).get('lost_packets')),
        }
    return row


def merged_hosts(doc):
    """Return hosts[] of a merged document, checked against what its schema requires."""
    if doc['merged_schema_version'] != 1:
        raise ToolError(
            f"merged_schema_version {_cut(str(doc['merged_schema_version']))} is not supported "
            '(1 is)')
    if isinstance(doc['observed_at_ns'], bool) or not isinstance(doc['observed_at_ns'], int):
        raise TypeError('observed_at_ns must be an integer')
    for key in ('participants', 'pairs', 'warnings'):
        _list(doc[key])
    hosts = _list(doc['hosts'])
    for host in hosts:
        for key in ('key', 'id', 'name'):
            if not isinstance(host[key], str):
                raise TypeError(f'a host needs a string {key}')
        if host['state'] not in HOST_STATES:
            raise ValueError(f"a host state is one of {', '.join(HOST_STATES)}")
        document = host.get('document')
        if document is not None and not isinstance(document, dict):
            raise TypeError('the document of a host is an object or null')
        clock = host.get('clock')
        if clock is not None:
            for key in ('offset_ns', 'error_ns', 'rtt_ns', 'samples'):
                _number(clock[key])
    return hosts


def merged_host_document(doc, host):
    """Return the document of the host ``host`` of a merged document, or raise ToolError."""
    hosts = merged_hosts(doc)
    ids = [_text(h['id']) for h in hosts[:MAX_HOSTS]]
    if host is None:
        raise ToolError(
            "a merged document of several hosts needs 'host': one of "
            f"{', '.join(ids) or '(none)'}")
    found = [h for h in hosts if h['id'] == host]
    if not found:
        raise ToolError(f"unknown host '{_cut(host)}'; the hosts: {', '.join(ids) or '(none)'}")
    if len(found) > 1:
        raise ToolError(f"the host id '{_cut(host)}' is not unique in the document")
    document = found[0].get('document')
    if document is None:
        raise ToolError(
            f"the host '{_cut(host)}' has no document (state {found[0]['state']})")
    return document


def merged_warning(warning):
    """Return a warning of a merged document as list_hosts says it."""
    return {
        'code': _text(warning['code'], MAX_CODE),
        'hosts': [_text(h) for h in _list(warning['hosts'])[:MAX_HOSTS]],
        'detail': _text(warning['detail'], MAX_LONG_TEXT)}


def host_row(host, warnings):
    """Return what list_hosts says about a host of a merged document."""
    clock = host.get('clock') or {}
    row = {
        'id': _text(host['id']), 'name': _text(host['name']),
        'state': _text(host['state'], MAX_CODE),
        'clock_offset_ns': _number(clock.get('offset_ns')),
        'clock_error_ns': _number(clock.get('error_ns')),
        'has_document': host.get('document') is not None,
        'warnings': list(dict.fromkeys(
            w['code'] for w in warnings if host['id'] in w['hosts']))[:MAX_HOST_WARNINGS],
    }
    if host.get('error'):
        row['error'] = _text(host['error'], MAX_LONG_TEXT)
    return row


def merged_row(pair):
    """Return what list_hosts says about a merged row, of at most MAX_ROW bytes."""
    flags = [f for f in FLAGS if f in _list(pair['flags'])]
    row = {
        'topic': _text(pair['topic']), 'writer': _text(pair['writer']),
        'reader': _text(pair['reader']), 'domain': _number(pair['domain']),
        'seen_by': [_text(h) for h in _list(pair['seen_by'])[:MAX_VIEWS]],
        'flags': flags, 'authority': _text(pair['authority']),
        'views': [
            {'host': _text(v['host']), 'transport': _text(v['transport'], MAX_CODE),
             'confidence': _text(v['confidence'], MAX_CODE),
             'problem_codes': _codes(v['problem_codes'], MAX_VIEW_CODES)}
            for v in _list(pair['views'])[:MAX_VIEWS]]}
    # The size is measured in bytes of the JSON (a character is up to 12 of them).
    for key in ('views', 'seen_by'):
        while len(_dumps(row)) > MAX_ROW and row[key]:
            row['truncated'] = True
            row[key].pop()
    for limit in (64, 16, 4, 0):
        if len(_dumps(row)) <= MAX_ROW:
            break
        row['truncated'] = True
        for key in ('topic', 'writer', 'reader', 'authority'):
            row[key] = row[key][:limit]
    return row


def document_summary(doc):
    """Return the numbers of a document that do not grow with the observed system."""
    pairs = [p for t in doc['topics'] for p in t['pairs']]
    unmatched = [t for t in doc['topics'] if t.get('unmatched_reasons')]
    transports = collections.Counter(p['transport'] for p in pairs)
    warnings = collections.Counter(w for p in pairs for w in p['warnings'])
    stats = doc.get('stats') or {}
    discovery = doc.get('discovery') or {}
    summary = {
        'domain': _number(doc['domain']),
        'observed_at': _text(doc['observed_at'], MAX_CODE),
        'observation_seconds': _number(doc['observation_seconds']),
        'topics': len(doc['topics']),
        'pairs': len(pairs),
        'by_transport': {_text(c, MAX_CODE): n for c, n in transports.most_common(20)},
        'warning_codes': {_text(c, MAX_CODE): n for c, n in warnings.most_common(20)},
        'unmatched_topics': len(unmatched),
        'unmatched': [
            {'topic': _text(t['topic']), 'reasons': _codes(t['unmatched_reasons'], 5)}
            for t in unmatched[:5]],
        'discovery': {
            'complete': _number(discovery.get('complete')),
            'stopped_on': _text(discovery.get('stopped_on'), MAX_CODE)},
        'stats': {'enabled': bool(stats.get('enabled'))},
    }
    if summary['stats']['enabled']:
        measured = [p['measured'] for p in pairs if (p.get('measured') or {}).get('available')]
        summary['stats']['pairs_measured'] = len(measured)
        summary['stats']['pairs_delivered'] = sum(1 for m in measured if m.get('delivered'))
    return summary


def problem_row(problem):
    """Return what the doctor tool says about a problem of a report."""
    return {
        'code': _text(problem['code'], MAX_CODE),
        'severity': _text(problem['severity'], MAX_CODE),
        'pairs': _number(problem['pairs']),
        'description': _text(problem['description'], MAX_LONG_TEXT),
        'remedy': _text(problem['remedy'], MAX_LONG_TEXT),
        'topics': [_text(t) for t in _list(problem['topics'])[:10]],
        'topics_total': len(problem['topics']),
    }


def change_row(kind, pair):
    """Return what the diff tool says about an added, changed or removed pair."""
    row = {'change': kind}
    for key in ('topic', 'writer_node', 'reader_node'):
        row[key] = _text(pair[key])
    if kind == 'changed':
        for side in ('from', 'to'):
            state = pair[side]          # the parts whose difference makes a pair a changed one
            row[side] = {
                'transport': _text(state['transport'], MAX_CODE),
                'confidence': _text(state['confidence'], MAX_CODE),
                'warnings': _codes(state['warnings']),
                'locator': _locator(state['locator']),
                'measured': _codes(state['measured']),
                'measured_locators': [
                    _locator(x) for x in _list(state['measured_locators'])[:MAX_LOCATORS]]}
    return row


def _when(doc):
    return {
        'observed_at': _text(doc['observed_at'], MAX_CODE), 'domain': _number(doc['domain'])}


def parse_codes(text):
    """Parse ``transport_viz --list-codes`` into {code: (description, remedy or None)}."""
    codes = {}
    code = None
    for line in text.splitlines():
        if line.startswith('    fix: ') and code:
            codes[code] = (codes[code][0], line[len('    fix: '):])
        elif line.startswith('    ') and code:
            codes[code] = (line.strip(), None)
        elif line.strip():
            code = line.strip()
            codes[code] = ('', None)
    return codes


# ---- the server ----

class Server:
    """Answers one message at a time; the tools run the binary."""

    def __init__(self, allow_dirs=(), version=''):
        self.version = version
        self.legacy = False
        self.allow_dirs = [os.path.realpath(d) for d in allow_dirs]
        self.snapshots = os.path.realpath(tempfile.mkdtemp(prefix='transport_viz_mcp_'))
        self.count = 0
        self.codes = None
        self.tools = {
            'list_pairs': self.list_pairs, 'list_hosts': self.list_hosts, 'doctor': self.doctor,
            'explain_code': self.explain_code, 'diff': self.diff}

    def close(self):
        shutil.rmtree(self.snapshots, ignore_errors=True)

    # -- protocol --

    def handle_line(self, line):
        """Return the answer to a line of the client (bytes), or None when it gets none."""
        try:
            message = _loads(line.decode('utf-8'))
        except (ValueError, RecursionError):
            return self._error(None, PARSE_ERROR, 'not a JSON message')
        return self.handle(message)

    def handle(self, message):
        if not isinstance(message, dict):
            return self._error(None, INVALID_REQUEST, 'a message is one JSON object')
        if 'method' not in message and ('result' in message or 'error' in message):
            return None                     # the server asks nothing, so it answers nothing
        ident = message.get('id')
        method = message.get('method')
        if 'id' in message and (
                isinstance(ident, bool) or not isinstance(ident, (int, float, str))):
            return self._error(None, INVALID_REQUEST, 'the id is a string or a number')
        if not isinstance(method, str) or message.get('jsonrpc') != '2.0':
            return self._error(ident, INVALID_REQUEST, 'not a JSON-RPC 2.0 request')
        if 'id' not in message:
            return None                     # a notification; a running call cannot be cancelled
        try:
            return {
                'jsonrpc': '2.0', 'id': ident,
                'result': self._request(method, message.get('params', {}))}
        except ProtocolError as e:
            return self._error(ident, e.code, str(e), e.data)
        except Exception as e:  # noqa: B902 - the server must outlive a bug in one request
            print(f'ros2 transport mcp: {method}: {e!r}', file=sys.stderr)
            return self._error(ident, INTERNAL_ERROR, f'internal error: {type(e).__name__}')

    def encode(self, answer):
        """Return the line of an answer; the server must outlive one that cannot be written."""
        try:
            text = _dumps(answer)
        except (TypeError, ValueError, RecursionError) as e:
            text = _dumps(self._error(
                answer.get('id'), INTERNAL_ERROR, f'internal error: {type(e).__name__}'))
        return text.encode('ascii') + b'\n'

    @staticmethod
    def _error(ident, code, message, data=None):
        error = {'code': code, 'message': message}
        if data is not None:
            error['data'] = data
        return {
            'jsonrpc': '2.0', **({} if ident is None else {'id': ident}), 'error': error}

    def _request(self, method, params):
        if not isinstance(params, dict):
            raise ProtocolError(INVALID_PARAMS, 'params must be an object')
        meta = params.get('_meta')
        meta = meta if isinstance(meta, dict) else {}
        info = {'name': 'fastdds_transport_viz_cli', 'version': self.version}
        modern = META_VERSION in meta
        if modern:
            asked = meta[META_VERSION]
            if not isinstance(asked, str):
                raise ProtocolError(INVALID_PARAMS, f'{META_VERSION} must be a string')
            if asked != VERSION:
                raise ProtocolError(
                    UNSUPPORTED_VERSION, 'unsupported protocol version',
                    {'supported': [VERSION], 'requested': _cut(asked)})
            if not isinstance(meta.get(META_CAPABILITIES), dict):
                raise ProtocolError(INVALID_PARAMS, f'_meta needs {META_CAPABILITIES}')
        elif method == 'initialize':
            self.legacy = True
            wanted = params.get('protocolVersion')
            return {
                'protocolVersion': wanted if wanted in LEGACY_VERSIONS else LEGACY_VERSIONS[0],
                'capabilities': {'tools': {}}, 'serverInfo': info,
                'instructions': INSTRUCTIONS}
        elif method == 'ping':
            return {}
        elif not self.legacy:
            raise ProtocolError(
                INVALID_PARAMS,
                f'_meta needs {META_VERSION} ({VERSION}), or initialize comes first '
                f"({', '.join(LEGACY_VERSIONS)})")

        if method == 'server/discover' and modern:
            result = {
                'supportedVersions': [VERSION], 'capabilities': {'tools': {}},
                'instructions': INSTRUCTIONS}
        elif method == 'tools/list':
            result = {'tools': list(TOOLS)}
        elif method == 'tools/call':
            result = self._call(params)
        else:
            raise ProtocolError(METHOD_NOT_FOUND, f'unknown method: {_cut(method)}')
        if modern:
            result['resultType'] = 'complete'
            result['_meta'] = {META_SERVER: info}
            if method != 'tools/call':
                result['ttlMs'] = 3600000
                result['cacheScope'] = 'public'
        return result

    def _call(self, params):
        name = params.get('name')
        tool = next((t for t in TOOLS if t['name'] == name), None)
        arguments = params.get('arguments', {})
        if tool is None:
            raise ProtocolError(INVALID_PARAMS, f'unknown tool: {_cut(str(name))}')
        if not isinstance(arguments, dict):
            raise ProtocolError(INVALID_PARAMS, 'arguments must be an object')
        try:
            check_arguments(tool['inputSchema'], arguments)
            result = self.tools[name](arguments)
        except ToolError as e:
            return {'content': [{'type': 'text', 'text': str(e)}], 'isError': True}
        return {
            'content': [{'type': 'text', 'text': _dumps(result)}],
            'structuredContent': result, 'isError': False}

    # -- tools --

    def list_pairs(self, arguments):
        if 'document' in arguments:
            self._no_observation(arguments, ('topic_regex', 'node_regex', 'all'))
            path = self._allowed(arguments['document'])
            return self._pairs(path, '', arguments)
        if 'host' in arguments:
            raise ToolError("'host' needs 'document': the merged document to read")
        self._check_rmw()
        path = self._snapshot(self.count + 1)
        try:
            _, notes = self._run(
                ['--json', *self._filters(arguments), *self._observation(arguments)], (0,),
                self._deadline(arguments), path)
            result = self._pairs(path, notes, arguments)
        except ToolError:
            _remove(path)
            raise
        self.count += 1                     # a call that fails takes no place
        _remove(self._snapshot(self.count - MAX_SNAPSHOTS))
        return result

    def _pairs(self, path, notes, arguments):
        doc = self._read(path)
        host = arguments.get('host')
        with _document_errors():
            merged = isinstance(doc, dict) and 'merged_schema_version' in doc
            if merged:
                doc = merged_host_document(doc, host)
            elif host is not None:
                raise ToolError("'host' is for a merged document; this one has a single host")
            rows = [pair_row(t, p) for t in _list(doc['topics']) for p in _list(t['pairs'])]
            head = {'summary': document_summary(doc), 'document': path, **_notes(notes)}
            if merged:
                head['host'] = host
        return page(head, 'pairs', rows, arguments, 20)

    def list_hosts(self, arguments):
        path = self._allowed(arguments['document'])
        doc = self._read(path)
        with _document_errors():
            if not isinstance(doc, dict) or 'merged_schema_version' not in doc:
                raise ToolError(
                    'not a merged document (no merged_schema_version); list_pairs reads a '
                    'document of a single host')
            hosts = merged_hosts(doc)
            warnings = [merged_warning(w) for w in _list(doc['warnings'])]
            rows = [merged_row(p) for p in _list(doc['pairs'])]
            head = {
                'summary': {
                    'observed_at_ns': _number(doc['observed_at_ns']),
                    'hosts': len(hosts), 'pairs': len(rows),
                    'by_flag': {f: sum(1 for r in rows if f in r['flags']) for f in FLAGS}},
                'hosts': [host_row(h, warnings) for h in hosts[:MAX_HOSTS]],
                'warnings': warnings[:MAX_WARNINGS], 'warnings_total': len(warnings),
                'document': path, 'head_truncated': len(hosts) > MAX_HOSTS
                or len(warnings) > MAX_WARNINGS}
            while len(_dumps(head)) > MAX_HEAD:      # the rows need room too
                head['head_truncated'] = True
                key = 'warnings' if head['warnings'] else 'hosts'
                if not head[key]:
                    break
                head[key].pop()
            # head + one row (which page() always adds) + the paging keys fit the cap
            assert len(_dumps(head)) + MAX_ROW + 200 <= MAX_RESULT, 'list_hosts head too big'
        return page(head, 'pairs', rows, arguments, 20)

    def doctor(self, arguments):
        argv = ['doctor', '--json', *self._filters(arguments)]
        if 'document' in arguments:
            self._no_observation(arguments)
            argv.append(self._allowed(arguments['document']))
            deadline = DOCUMENT_SECONDS
        else:
            self._check_rmw()
            argv += self._observation(arguments)
            deadline = self._deadline(arguments)
        out, notes = self._run(argv, (0, 1, 2), deadline)
        with _document_errors():
            report = _loads(out)
            rows = [problem_row(p) for p in report['problems']]
            counts = collections.Counter(p['severity'] for p in rows)
            head = {
                'worst': _text(report['worst'], MAX_CODE), 'pairs': _number(report['pairs']),
                'counts': {s: counts[s] for s in ('error', 'warning', 'info')},
                **_notes(notes)}
        return page(head, 'problems', rows, arguments, 10)

    def explain_code(self, arguments):
        if self.codes is None:
            self.codes = parse_codes(self._run(['--list-codes'], (0,), CALL_SECONDS)[0])
        code = arguments['code']
        if code not in self.codes:
            close = difflib.get_close_matches(code, self.codes, 5)
            hint = f"; close: {', '.join(close)}" if close else ''
            raise ToolError(f"unknown code '{code}'{hint}")
        description, remedy = self.codes[code]
        return {'code': code, 'description': description, 'remedy': remedy}

    def diff(self, arguments):
        argv = [
            'diff', self._allowed(arguments['before']), self._allowed(arguments['after']),
            '--json', '--changes-only', *self._filters(arguments)]
        if 'key' in arguments:
            argv += ['--key', arguments['key']]
        out, notes = self._run(argv, (0, 1), DOCUMENT_SECONDS)
        with _document_errors():
            doc = _loads(out)
            changes = doc['changes']
            rows = [
                change_row(kind, pair) for kind in ('added', 'changed', 'removed')
                for pair in changes[kind + '_pairs']]
            head = {
                'summary': {
                    'added': len(changes['added_pairs']),
                    'changed': len(changes['changed_pairs']),
                    'removed': len(changes['removed_pairs']),
                    'key': _text(changes['key'], MAX_CODE),
                    'before': _when(changes['before']), 'after': _when(doc)},
                **_notes(notes)}
        return page(head, 'changes', rows, arguments, 20)

    # -- running the binary --

    @staticmethod
    def _no_observation(arguments, more=()):
        extra = [k for k in (*_OBSERVE, *more) if k in arguments]
        if extra:
            raise ToolError(f"not with 'document', which is read as it is: {', '.join(extra)}")

    @staticmethod
    def _check_rmw():
        message = rmw_error()
        if message:
            raise ToolError(message)

    @staticmethod
    def _filters(arguments):
        argv = []
        if 'topic_regex' in arguments:
            argv += ['--topic', arguments['topic_regex']]
        if 'node_regex' in arguments:
            argv += ['--node', arguments['node_regex']]
        if arguments.get('all'):
            argv.append('--all')
        return argv

    @staticmethod
    def _observation(arguments):
        argv = []
        if arguments.get('stats'):
            argv.append('--stats')
        if 'domain' in arguments:
            argv += ['--domain', str(arguments['domain'])]
        if 'timeout_s' in arguments:
            argv += ['--timeout', f"{arguments['timeout_s']:g}"]
        return argv

    @staticmethod
    def _deadline(arguments):
        # the default --timeout of the binary (#405)
        default = 30 if arguments.get('stats') else 6
        return arguments.get('timeout_s', default) + OBSERVE_EXTRA_SECONDS

    def _run(self, argv, accepted, seconds, path=None):
        """
        Run the binary and return (stdout, stderr); stdout goes to ``path`` when given.

        Both go to files: no pipe can fill up, and nothing of the child reaches the client. The
        child does not get stdin, which is the client's.
        """
        binary = find_binary()
        if binary is None:
            raise ToolError(
                f"'{BINARY_NAME}' not found: build and source the {BINARY_PACKAGE} package in "
                'the environment the server is started from')
        logs = os.path.join(self.snapshots, 'log')
        try:
            with tempfile.TemporaryFile(dir=self.snapshots) as err, (
                    open(path, 'w+b') if path
                    else tempfile.TemporaryFile(dir=self.snapshots)) as out:
                code = self._wait([binary, *argv], out, err, logs, seconds)
                err.seek(0)
                notes = err.read().decode('utf-8', 'replace')[-2000:].strip()
                out.seek(0)
                text = '' if path else out.read().decode('utf-8', 'replace')
        except OSError as e:
            raise ToolError(f'cannot run {binary}: {e}')
        finally:
            shutil.rmtree(logs, ignore_errors=True)
        if code not in accepted:
            raise ToolError(f'{BINARY_NAME} exited with {code}: {notes}')
        return text, notes

    @staticmethod
    def _wait(argv, out, err, logs, seconds):
        """Run ``argv`` and return its exit code; it does not outlive the call."""
        child = subprocess.Popen(
            argv, stdin=subprocess.DEVNULL, stdout=out, stderr=err,
            env={**os.environ, 'ROS_LOG_DIR': logs})
        try:
            return child.wait(timeout=seconds)
        except subprocess.TimeoutExpired:
            raise ToolError(f'{BINARY_NAME} did not finish within {seconds:g} s')
        finally:
            if child.poll() is None:        # also when the server is told to stop
                child.terminate()
                try:
                    child.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    child.kill()
                    child.wait()

    # -- documents --

    def _snapshot(self, number):
        return os.path.join(self.snapshots, f'{number}.json')

    def _allowed(self, path):
        """Return the real path of a document the client may name, or raise ToolError."""
        real = os.path.realpath(path)
        if not any(
                os.path.commonpath([real, d]) == d for d in (self.snapshots, *self.allow_dirs)):
            raise ToolError(
                'the document is neither one list_pairs saved nor in an --allow-dir directory '
                'of the server')
        try:
            info = os.stat(real)
        except OSError:
            raise ToolError(
                'no such document; of those list_pairs saved, the server keeps the last '
                f'{MAX_SNAPSHOTS}: call list_pairs again')
        if not stat.S_ISREG(info.st_mode):
            raise ToolError('the document is not a regular file')
        if info.st_size > MAX_DOCUMENT:
            raise ToolError(f'the document has more than {MAX_DOCUMENT // 1024 // 1024} MiB')
        return real

    @staticmethod
    def _read(path):
        """Read a document; of JSON Lines (--watch --json) the last one, as the binary does."""
        try:
            with open(path, encoding='utf-8', errors='replace') as f:
                text = f.read(MAX_DOCUMENT + 1)
        except OSError as e:
            raise ToolError(f'cannot read the document: {e.strerror}')
        try:
            return _loads(text)
        except (ValueError, RecursionError):
            lines = text.strip().split('\n')
        try:
            return _loads(lines[-1])
        except (ValueError, RecursionError):
            raise ToolError('the document is not JSON')


class _document_errors:
    """Turn what a malformed document raises into a ToolError."""

    def __enter__(self):
        return self

    def __exit__(self, kind, value, traceback):
        if kind is not None and issubclass(
                kind, (KeyError, TypeError, AttributeError, ValueError, IndexError)):
            raise ToolError(f'not a document of {BINARY_NAME} ({kind.__name__}: {value})')
        return False


def _notes(text):
    return {'notes': text[-MAX_LONG_TEXT:]} if text else {}


def _remove(path):
    try:
        os.unlink(path)
    except FileNotFoundError:
        pass


def _stop(signum, frame):
    raise SystemExit(0)


def serve(allow_dirs=(), version=''):
    """Serve the client on stdin and stdout until stdin ends."""
    # The protocol keeps a stdout of its own: whatever else writes to fd 1 goes to stderr.
    client = os.fdopen(os.dup(1), 'wb')
    os.dup2(2, 1)
    signal.signal(signal.SIGTERM, _stop)
    if signal.getsignal(signal.SIGHUP) != signal.SIG_IGN:       # nohup
        signal.signal(signal.SIGHUP, _stop)
    server = Server(allow_dirs, version)
    try:
        for line in sys.stdin.buffer:
            if not line.strip():
                continue
            answer = server.handle_line(line)
            if answer is not None:
                client.write(server.encode(answer))
                client.flush()
    except (KeyboardInterrupt, BrokenPipeError):
        pass
    finally:
        server.close()
    return 0
