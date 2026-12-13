# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Locate and run the transport_viz binary of fastdds_transport_viz.

The C++ binary keeps all Fast DDS logic and rendering; this package only translates
ros2cli arguments and replaces the current process with the binary, so tables, colors,
``--watch`` terminal handling, JSON output, ``diff``, ``whatif`` and exit codes are exactly the
binary's.
"""
import argparse
import os
import re
import shutil
import sys

BINARY_PACKAGE = 'fastdds_transport_viz'
BINARY_NAME = 'transport_viz'
# RMWs the binary starts on (rmw_fastrtps_dynamic_cpp with a warning of its own).
SUPPORTED_RMW = ('rmw_fastrtps_cpp', 'rmw_fastrtps_dynamic_cpp')
# Overrides the lookup (tests use it to substitute a fake binary).
BINARY_ENV = 'TRANSPORT_VIZ_BINARY'


class _MatrixAction(argparse.Action):
    """Keep the axis of --matrix and --matrix-all, the last one given; --matrix-all sticks."""

    def __call__(self, parser, namespace, values, option_string=None):
        before = getattr(namespace, self.dest, None)
        every = option_string == '--matrix-all' or (before and before[0] == '--matrix-all')
        setattr(namespace, self.dest, ('--matrix-all' if every else '--matrix', values))


def _add_matrix_arguments(add, ignored):
    add(
        '--matrix', action=_MatrixAction, dest='matrix', choices=['host', 'node', 'process'],
        metavar='AXIS',
        help='host|node|process: instead of the table, a matrix of the pairs with a row per '
             'host, node or process that writes and a column per one that reads; a cell counts '
             "the pairs between the two by transport, 'SHM 120, NONE 2!', with a '!' where one "
             'of them has an error or a warning and with --stats the packets lost. A process is '
             'host(pid) with --stats, else its part of the GUID prefix. Nodes and processes: the '
             '12 rows and columns with the most pairs, the others (two or more) counted under '
             "'+N more', where on a terminal the columns that do not fit go too (not with "
             '--wide). Not with '
             '--sort, --top, --view, -v, --explain, --locators, --advise, --group; ignored with '
             f'{ignored}')
    add(
        '--matrix-all', action=_MatrixAction, dest='matrix', choices=['host', 'node', 'process'],
        metavar='AXIS',
        help='--matrix, with every row and column')


def _matrix_argv(args):
    """Return --matrix or --matrix-all with its axis: they share a destination."""
    value = getattr(args, 'matrix', None)
    return list(value) if value else []


def add_list_arguments(parser, exclude=()):
    """Mirror the options of ``transport_viz`` (see its ``--help``), except ``exclude``."""
    def add(*names, **kwargs):
        if not set(names) & set(exclude):
            parser.add_argument(*names, **kwargs)

    add(
        '--domain', type=int, metavar='ID',
        help='DDS domain id (default: $ROS_DOMAIN_ID or 0)')
    add(
        '--timeout', type=float, metavar='SEC',
        help='max time to wait for discovery (default: 6, 30 with --stats)')
    add(
        '--quiet', type=float, metavar='SEC',
        help='stop early after this many seconds without discovery events '
             '(default: 1; a one-shot run never before 3.5 s, --watch has no such floor; '
             'with --stats also once every participant with statistics has '
             'been heard from and the traffic entries measured towards a discovered reader '
             'stop growing for max(--quiet, 3) s, never before 5 s; --watch --stats draws '
             'its first frame once discovery is quiet and 5 s have passed; a one-shot run '
             'waits up to 2 s more while a discovered participant has no endpoint)')
    add(
        '--topic', metavar='REGEX',
        help='only show topics whose (ROS) name matches the regex')
    add(
        '--node', metavar='REGEX',
        help='only show pairs where the writer or the reader belongs to a node whose full '
             "name matches the regex (that node's unpaired endpoints are kept too)")
    add(
        '--problems', action='store_true',
        help='only show the pairs with an error or a warning, as doctor counts them')
    add(
        '--transport', metavar='LIST',
        help='only show the pairs whose transport is one of the comma separated list: UDPv4, '
             'UDPv6, TCPv4, TCPv6, SHM, DATA_SHARING, NONE')
    add(
        '--code', metavar='LIST',
        help='only show the pairs that carry one of the comma separated reason codes (see '
             'transport_viz --list-codes), and the topics without pairs that do'
             '. The three combine and apply to --json and --csv too; a topic counts the '
             'pairs shown, and a line at the foot of the table counts them before and after')
    add(
        '--sort', metavar='KEY',
        help='order the rows by name (default), transport, latency, hz, loss, bytes or '
             'severity: what there is to look at comes first (the farthest transport, the '
             'slowest, the busiest, the most lost, errors before warnings), a row without '
             'the value last, equal rows by name')
    add(
        '--top', type=int, metavar='N',
        help='show at most this many rows of the table, the rest counted in a line at its '
             'foot (with --json and --csv: the first N topics). With --watch both are of every '
             'frame')
    add(
        '--all', action='store_true',
        help='include services/actions and non-ROS DDS topics (a service or an action is one '
             'SERVICE / ACTION row per client-server pair, not its raw rq/ and rr/ topics; '
             'the parameter and type description services of a node that no client calls '
             "are folded into one 'SERVICE <node>/*' row)")
    add(
        '--no-fold', action='store_true',
        help='do not fold the services of a node (see --all)')
    add(
        '-v', '--verbose', action='store_true',
        help='expand writer -> reader pairs under each topic (and do not fold the '
             'services of a node)')
    add(
        '--explain', action='store_true',
        help='print a legend for every reason code used')
    add(
        '--locators', action='store_true',
        help='add a line under each pair with the locator the tool selected and the '
             'locators that actually carried packets (implies -v; ignored with --json, '
             'which always carries them)')
    add(
        '--advise', action='store_true',
        help="add a 'fix <code>: ...' line under each pair for its reason codes that have a "
             'remedy, and the remedy under each code of the legend (implies -v and --explain; '
             'ignored with --json, which always carries them as reason_code_remedies)')
    add(
        '--group', action='store_true',
        help='with the pairs (implies -v): the pairs of a topic with the same member, '
             'transport, confidence, reason codes and hosts under one line that says them once, '
             "with the first 5 of them and '+N more'; a pair with a problem (an error, a warning, "
             "a '!' code; with --stats a loss, a resend, measured=none or no rate where "
             'another pair of the topic has one) stays on its own and comes first, then a '
             'pair with a mark (ignored with --json and --csv)')
    add(
        '--group-all', action='store_true',
        help='--group, with every pair of a group listed')
    add(
        '--summary', action='store_const', const='--summary', dest='summary',
        help='print the summary line on top of the table without a terminal too: the topics and '
             'pairs shown, the pairs of each transport, the error and warning codes in use (the '
             'numbers of doctor), the hosts and nodes, and where the colors are on a bar of the '
             'shares under it (default: only when stdout is a terminal, and a view without a '
             'topic has none; ignored with --json and --csv)')
    add(
        '--no-summary', action='store_const', const='--no-summary', dest='summary',
        help='no summary line, on a terminal either (of the two options the last one given '
             'counts)')
    _add_matrix_arguments(add, '--json and --csv')
    add(
        '--json', action='store_true',
        help='emit JSON (schema_version 1) instead of a table')
    add(
        '--csv', action='store_true',
        help='emit CSV instead of a table: a header row, then one row per writer -> reader '
             'pair (RFC 4180 quoting, an empty cell where --json has null); with --watch the '
             'header comes once and every frame appends its rows, told apart by observed_at')
    add(
        '--stats', action='store_true',
        help='also subscribe to the Fast DDS statistics topics and show the transport that '
             'actually carried packets; observed nodes must run with '
             'FASTDDS_STATISTICS="RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;HISTORY_LATENCY_TOPIC;'
             'PHYSICAL_DATA_TOPIC;DATA_COUNT_TOPIC;'
             'RESENT_DATAS_TOPIC;HEARTBEAT_COUNT_TOPIC;ACKNACK_COUNT_TOPIC;'
             'NACKFRAG_COUNT_TOPIC;GAP_COUNT_TOPIC"')
    add(
        '--color', choices=['auto', 'always', 'never'], metavar='MODE',
        help='auto|always|never: ANSI colors for transports and warnings '
             '(default: auto = only when stdout is a terminal; honours NO_COLOR)')
    add(
        '--view', choices=['simple', 'detailed'], metavar='MODE',
        help='simple|detailed: simple says in words whether the pairs of a topic communicate and '
             'what is wrong; detailed has the types, rates and reason codes of every topic '
             '(default: $TRANSPORT_VIZ_VIEW, else simple; -v, --explain, --locators, --advise and '
             '--group mean detailed; ignored with --json and --csv)')
    add(
        '--wide', action='store_true',
        help='on a terminal, the detailed table shows the transport and the problems only, '
             'shortened to its width; --wide prints the rows in full, as without a terminal '
             "(the host ids, the measured transport, the maximum latency and the 'codes:' line); "
             '--explain adds the reason codes; the simple view shortens TOPIC and wraps its '
             'problem lines (--watch still cuts lines at the edge)')
    add(
        '--watch', action='store_true',
        help='keep observing and re-render every --interval seconds, marking added (+), '
             'changed (~) and removed (-) pairs; on a terminal, keys: q quit, p pause, '
             'd simple or detailed view, v pairs, e legend, a all, l locators, f fixes, '
             'arrows or j/k, PgUp/PgDn or b/Space, Home/End or g/G scroll, ? help. With --json, '
             'emits one compact document per line '
             '(JSON Lines) with a `changes` object')
    add(
        '--interval', type=float, metavar='SEC',
        help='refresh period for --watch (default: 2)')
    add(
        '--publish', action='store_true',
        help='with --watch: also publish every frame as the one-line document of '
             '--watch --json, a std_msgs/msg/String on /transport_viz/document (reliable, '
             'keep last 1), so that `ros2 bag record` has it next to the data; the table, '
             "--json or --csv on stdout stay as they are. The topic is the tool's own: it is "
             'in no document, with its readers')


# (argparse destination, binary option, takes a value)
_LIST_OPTIONS = (
    ('domain', '--domain', True),
    ('timeout', '--timeout', True),
    ('quiet', '--quiet', True),
    ('topic', '--topic', True),
    ('node', '--node', True),
    ('problems', '--problems', False),
    ('transport', '--transport', True),
    ('code', '--code', True),
    ('sort', '--sort', True),
    ('top', '--top', True),
    ('all', '--all', False),
    ('no_fold', '--no-fold', False),
    ('verbose', '-v', False),
    ('explain', '--explain', False),
    ('locators', '--locators', False),
    ('advise', '--advise', False),
    ('group', '--group', False),
    ('group_all', '--group-all', False),
    ('json', '--json', False),
    ('csv', '--csv', False),
    ('stats', '--stats', False),
    ('color', '--color', True),
    ('view', '--view', True),
    ('wide', '--wide', False),
    ('watch', '--watch', False),
    ('interval', '--interval', True),
    ('publish', '--publish', False),
)


def exact_topic_regex(names):
    """Return the --topic regex of exactly these topic names (a missing leading / is added)."""
    escaped = [re.escape(n if n.startswith('/') else '/' + n) for n in names]
    return f'^{escaped[0]}$' if len(escaped) == 1 else f'^(?:{"|".join(escaped)})$'


def list_argv(args):
    """Translate parsed ``list`` arguments into transport_viz arguments."""
    argv = []
    names = getattr(args, 'topic_names', None)
    for dest, option, has_value in _LIST_OPTIONS:
        value = getattr(args, dest, None)
        if dest == 'topic' and names:
            value = exact_topic_regex(names)
        if has_value:
            if value is not None:
                argv += [option, _format(value)]
        elif value:
            argv.append(option)
    return argv + _summary_argv(args) + _matrix_argv(args)


def _summary_argv(args):
    """Return --summary or --no-summary, the one given last: they share a destination."""
    value = getattr(args, 'summary', None)
    return [value] if value else []


# `diff` takes the view and rendering options of `list` (not the observation ones)
_DIFF_OPTIONS = tuple(
    o for o in _LIST_OPTIONS
    if o[0] not in ('domain', 'timeout', 'quiet', 'watch', 'interval', 'publish', 'csv')) + (
    ('key', '--key', True),
    ('changes_only', '--changes-only', False),
)


def add_diff_arguments(parser):
    """Mirror the options of ``transport_viz diff`` (see its ``--help``)."""
    parser.add_argument(
        'before', metavar='BEFORE',
        help='a --json document of transport_viz (a JSON Lines file of --watch --json '
             "counts by its last document; '-' reads stdin)")
    parser.add_argument(
        'after', metavar='AFTER', help='the document to compare it with')
    parser.add_argument(
        '--key', choices=['node', 'guid'], metavar='MODE',
        help='node|guid: match the pairs of the two documents by (topic, writer node, reader '
             'node), which survives restarting the nodes (default), or by their GUIDs as '
             '--watch does')
    parser.add_argument(
        '--changes-only', action='store_true',
        help='only the topics with an added, changed or removed pair (with --json, `topics` '
             'is pruned the same way)')
    parser.add_argument(
        '--topic', metavar='REGEX',
        help='only compare topics whose (ROS) name matches the regex')
    parser.add_argument(
        '--node', metavar='REGEX',
        help='only compare pairs where the writer or the reader belongs to a node whose '
             'full name matches the regex')
    parser.add_argument(
        '--problems', action='store_true',
        help='only show the pairs with an error or a warning, as doctor counts them')
    parser.add_argument(
        '--transport', metavar='LIST',
        help='only show the pairs whose transport is one of the comma separated list: UDPv4, '
             'UDPv6, TCPv4, TCPv6, SHM, DATA_SHARING, NONE')
    parser.add_argument(
        '--code', metavar='LIST',
        help='only show the pairs that carry one of the comma separated reason codes (see '
             'transport_viz --list-codes), and the topics without pairs that do'
             '. The three choose what is shown, not what is compared')
    parser.add_argument(
        '--sort', metavar='KEY',
        help='order the rows by name (default), transport, latency, hz, loss, bytes or '
             'severity: what there is to look at comes first (the farthest transport, the '
             'slowest, the busiest, the most lost, errors before warnings), a row without '
             'the value last, equal rows by name')
    parser.add_argument(
        '--top', type=int, metavar='N',
        help='show at most this many rows of the table, the rest counted in a line at its '
             'foot (with --json and --csv: the first N topics). Neither changes what is compared')
    parser.add_argument(
        '--all', action='store_true',
        help='include services/actions and non-ROS DDS topics (a service or an action is one '
             'SERVICE / ACTION row per client-server pair, not its raw rq/ and rr/ topics; '
             'the parameter and type description services of a node that no client calls '
             "are folded into one 'SERVICE <node>/*' row)")
    parser.add_argument(
        '--no-fold', action='store_true',
        help='do not fold the services of a node (see --all)')
    parser.add_argument(
        '-v', '--verbose', action='store_true',
        help='expand writer -> reader pairs under each topic (and do not fold the '
             'services of a node)')
    parser.add_argument(
        '--explain', action='store_true',
        help='print a legend for every reason code used')
    parser.add_argument(
        '--locators', action='store_true',
        help='add a line under each pair with the selected and measured locators (implies -v)')
    parser.add_argument(
        '--advise', action='store_true',
        help="add a 'fix <code>: ...' line under each pair for its reason codes that have a "
             'remedy (implies -v and --explain)')
    parser.add_argument(
        '--group', action='store_true',
        help='with the pairs (implies -v): the pairs of a topic with the same member, '
             'transport, confidence, reason codes and hosts under one line that says them once, '
             "with the first 5 of them and '+N more'; a pair with a problem (an error, a warning, "
             "a '!' code; with --stats a loss, a resend, measured=none or no rate where "
             'another pair of the topic has one) stays on its own and comes first, then a '
             'pair with a mark (ignored with --json)')
    parser.add_argument(
        '--group-all', action='store_true',
        help='--group, with every pair of a group listed')
    parser.add_argument(
        '--summary', action='store_const', const='--summary', dest='summary',
        help='print the summary line on top of the table without a terminal too: the topics and '
             'pairs shown, the pairs of each transport, the error and warning codes in use (the '
             'numbers of doctor), the hosts and nodes, and where the colors are on a bar of the '
             'shares under it (default: only when stdout is a terminal, and a view without a '
             'topic has none; ignored with --json)')
    parser.add_argument(
        '--no-summary', action='store_const', const='--no-summary', dest='summary',
        help='no summary line, on a terminal either (of the two options the last one given '
             'counts)')
    _add_matrix_arguments(parser.add_argument, '--json')
    parser.add_argument(
        '--json', action='store_true',
        help='emit the after document plus a `changes` object (schema_version 1) instead of '
             'a table')
    parser.add_argument(
        '--stats', action='store_true',
        help='accepted for symmetry with list; the documents decide whether measured '
             'transports are shown')
    parser.add_argument(
        '--color', choices=['auto', 'always', 'never'], metavar='MODE',
        help='auto|always|never: ANSI colors for transports, warnings and marks '
             '(default: auto = only when stdout is a terminal; honours NO_COLOR)')
    parser.add_argument(
        '--view', choices=['simple', 'detailed'], metavar='MODE',
        help='simple|detailed: simple says in words whether the pairs of a topic communicate and '
             'what is wrong; detailed has the types, rates and reason codes of every topic '
             '(default: $TRANSPORT_VIZ_VIEW, else simple; -v, --explain, --locators, --advise and '
             '--group mean detailed; ignored with --json)')
    parser.add_argument(
        '--wide', action='store_true',
        help='do not shorten the rows of the table to the width of the terminal')


def diff_argv(args):
    """Translate parsed ``diff`` arguments into transport_viz arguments."""
    argv = ['diff', args.before, args.after]
    for dest, option, has_value in _DIFF_OPTIONS:
        value = getattr(args, dest, None)
        if has_value:
            if value is not None:
                argv += [option, _format(value)]
        elif value:
            argv.append(option)
    return argv + _summary_argv(args) + _matrix_argv(args)


# `whatif` takes one document and the options of `diff` that fit a prediction (#250)
_WHATIF_OPTIONS = tuple(o for o in _DIFF_OPTIONS if o[0] not in ('stats', 'key'))


def add_whatif_arguments(parser):
    """Mirror the options of ``transport_viz whatif`` (see its ``--help``)."""
    parser.add_argument(
        'document', metavar='DOCUMENT',
        help='a --json document of transport_viz (a JSON Lines file of --watch --json '
             "counts by its last document; '-' reads stdin)")
    parser.add_argument(
        '--set', metavar='SETTING', required=True, action='append',
        help='KEY=VALUE[@topic=REGEX][@node=REGEX][@role=writer|reader], may be repeated (the '
             'last one wins); the selectors say which endpoints get it, all of the document '
             'by default. Settings: reliability=RELIABLE|BEST_EFFORT, '
             'durability=VOLATILE|TRANSIENT_LOCAL|TRANSIENT|PERSISTENT, datasharing=off, '
             'builtin_transports=UDPv4 (per participant, so only @node=)')
    parser.add_argument(
        '--changes-only', action='store_true',
        help='only the topics with a pair that moves (with --json, `topics` is pruned the '
             'same way)')
    parser.add_argument(
        '--topic', metavar='REGEX',
        help='only show topics whose (ROS) name matches the regex')
    parser.add_argument(
        '--node', metavar='REGEX',
        help='only show pairs where the writer or the reader belongs to a node whose full '
             'name matches the regex')
    parser.add_argument(
        '--problems', action='store_true',
        help='only show the pairs with an error or a warning, as doctor counts them')
    parser.add_argument(
        '--transport', metavar='LIST',
        help='only show the pairs whose transport is one of the comma separated list: UDPv4, '
             'UDPv6, TCPv4, TCPv6, SHM, DATA_SHARING, NONE')
    parser.add_argument(
        '--code', metavar='LIST',
        help='only show the pairs that carry one of the comma separated reason codes (see '
             'transport_viz --list-codes), and the topics without pairs that do'
             '. The three choose what is shown, not what is compared')
    parser.add_argument(
        '--sort', metavar='KEY',
        help='order the rows by name (default), transport, latency, hz, loss, bytes or '
             'severity: what there is to look at comes first (the farthest transport, the '
             'slowest, the busiest, the most lost, errors before warnings), a row without '
             'the value last, equal rows by name')
    parser.add_argument(
        '--top', type=int, metavar='N',
        help='show at most this many rows of the table, the rest counted in a line at its '
             'foot (with --json and --csv: the first N topics). Neither changes what is compared')
    parser.add_argument(
        '--all', action='store_true',
        help='include services/actions and non-ROS DDS topics (a service or an action is one '
             'SERVICE / ACTION row per client-server pair, not its raw rq/ and rr/ topics; '
             'the parameter and type description services of a node that no client calls '
             "are folded into one 'SERVICE <node>/*' row)")
    parser.add_argument(
        '--no-fold', action='store_true',
        help='do not fold the services of a node (see --all)')
    parser.add_argument(
        '-v', '--verbose', action='store_true',
        help='expand writer -> reader pairs under each topic (and do not fold the '
             'services of a node)')
    parser.add_argument(
        '--explain', action='store_true',
        help='print a legend for every reason code used')
    parser.add_argument(
        '--locators', action='store_true',
        help='add a line under each pair with the selected locator (implies -v)')
    parser.add_argument(
        '--advise', action='store_true',
        help="add a 'fix <code>: ...' line under each pair for its reason codes that have a "
             'remedy (implies -v and --explain)')
    parser.add_argument(
        '--group', action='store_true',
        help='with the pairs (implies -v): the pairs of a topic with the same member, '
             'transport, confidence, reason codes and hosts under one line that says them once, '
             "with the first 5 of them and '+N more'; a pair with a problem (an error, a warning, "
             "a '!' code; with --stats a loss, a resend, measured=none or no rate where "
             'another pair of the topic has one) stays on its own and comes first, then a '
             'pair with a mark (ignored with --json)')
    parser.add_argument(
        '--group-all', action='store_true',
        help='--group, with every pair of a group listed')
    parser.add_argument(
        '--summary', action='store_const', const='--summary', dest='summary',
        help='print the summary line on top of the table without a terminal too: the topics and '
             'pairs shown, the pairs of each transport, the error and warning codes in use (the '
             'numbers of doctor), the hosts and nodes, and where the colors are on a bar of the '
             'shares under it (default: only when stdout is a terminal, and a view without a '
             'topic has none; ignored with --json)')
    parser.add_argument(
        '--no-summary', action='store_const', const='--no-summary', dest='summary',
        help='no summary line, on a terminal either (of the two options the last one given '
             'counts)')
    _add_matrix_arguments(parser.add_argument, '--json')
    parser.add_argument(
        '--json', action='store_true',
        help='emit the predicted document plus a `changes` object (schema_version 1) instead '
             'of a table')
    parser.add_argument(
        '--color', choices=['auto', 'always', 'never'], metavar='MODE',
        help='auto|always|never: ANSI colors for transports, warnings and marks '
             '(default: auto = only when stdout is a terminal; honours NO_COLOR)')
    parser.add_argument(
        '--view', choices=['simple', 'detailed'], metavar='MODE',
        help='simple|detailed: simple says in words whether the pairs of a topic communicate and '
             'what is wrong; detailed has the types, rates and reason codes of every topic '
             '(default: $TRANSPORT_VIZ_VIEW, else simple; -v, --explain, --locators, --advise and '
             '--group mean detailed; ignored with --json)')
    parser.add_argument(
        '--wide', action='store_true',
        help='do not shorten the rows of the table to the width of the terminal')


def whatif_argv(args):
    """Translate parsed ``whatif`` arguments into transport_viz arguments."""
    argv = ['whatif', args.document]
    for setting in args.set:
        argv += ['--set', setting]
    for dest, option, has_value in _WHATIF_OPTIONS:
        value = getattr(args, dest, None)
        if has_value:
            if value is not None:
                argv += [option, _format(value)]
        elif value:
            argv.append(option)
    return argv + _summary_argv(args) + _matrix_argv(args)


# `doctor` observes like `list`, or reads a saved document, and prints a report instead of the
# table (#247, #256); its --top is of the codes of the report, not of the rows of a table
_DOCTOR_REJECTED = ('--problems', '--transport', '--code', '--sort', '--no-fold', '-v',
                    '--verbose', '--explain', '--locators', '--advise', '--group', '--group-all',
                    '--summary', '--no-summary', '--matrix', '--matrix-all', '--csv', '--view',
                    '--wide', '--watch', '--interval', '--publish')
_DOCTOR_OPTIONS = tuple(
    o for o in _LIST_OPTIONS
    if o[0] not in (
        'problems', 'transport', 'code', 'sort', 'top', 'no_fold', 'verbose', 'explain',
        'locators', 'advise', 'group', 'group_all', 'csv', 'view', 'wide', 'watch',
        'interval', 'publish')) + (
    ('top', '--top', True),
)


def add_doctor_arguments(parser):
    """Mirror the options of ``transport_viz doctor`` (see its ``--help``)."""
    parser.add_argument(
        'document', metavar='DOCUMENT', nargs='?',
        help="a --json document of transport_viz to report on instead of observing ('-' reads "
             'stdin; a JSON Lines file of --watch --json counts by its last document)')
    add_list_arguments(parser, exclude=_DOCTOR_REJECTED + ('--json', '--top'))
    parser.add_argument(
        '--json', action='store_true',
        help='emit the report as a JSON document of its own (doctor_version 1) with every '
             'problem, info included, whatever --top says')
    parser.add_argument(
        '--top', type=int, metavar='N',
        help='show at most this many error and warning codes, the rest counted (default: 10)')


def doctor_argv(args):
    """Translate parsed ``doctor`` arguments into transport_viz arguments."""
    argv = ['doctor']
    for dest, option, has_value in _DOCTOR_OPTIONS:
        value = getattr(args, dest, None)
        if has_value:
            if value is not None:
                argv += [option, _format(value)]
        elif value:
            argv.append(option)
    if args.document is not None:
        argv.append(args.document)
    return argv


# `check` observes like `doctor`, or reads a saved document, and checks a policy (#249)
_CHECK_OPTIONS = tuple(o for o in _DOCTOR_OPTIONS if o[0] != 'top')


def add_check_arguments(parser):
    """Mirror the options of ``transport_viz check`` (see its ``--help``)."""
    # --top and --sort of `list` are not options here, and must not be read as --topic (#283)
    parser.allow_abbrev = False
    parser.add_argument(
        'document', metavar='DOCUMENT', nargs='?',
        help="a --json document of transport_viz to check instead of observing ('-' reads "
             'stdin; a JSON Lines file of --watch --json counts by its last document)')
    parser.add_argument(
        '--expect', metavar='FILE', required=True, action='append',
        help='the policy: {"expect_version": 1, "rules": [...]}, see '
             'schema/transport_viz_expect.schema.json')
    add_list_arguments(parser, exclude=_DOCTOR_REJECTED + ('--json', '--top'))
    parser.add_argument(
        '--json', action='store_true',
        help='emit the result as a JSON document of its own (check_version 1) with every '
             'violation')


def check_argv(args):
    """Translate parsed ``check`` arguments into transport_viz arguments."""
    argv = ['check']
    for expect in args.expect:
        argv += ['--expect', expect]
    for dest, option, has_value in _CHECK_OPTIONS:
        value = getattr(args, dest, None)
        if has_value:
            if value is not None:
                argv += [option, _format(value)]
        elif value:
            argv.append(option)
    if args.document is not None:
        argv.append(args.document)
    return argv


# `advise` observes like `check`, or reads a saved document, and prints configuration (#248)
_ADVISE_OPTIONS = _CHECK_OPTIONS + (
    ('kind', '--kind', True),
    ('target', '--target', True),
)


def add_advise_arguments(parser):
    """Mirror the options of ``transport_viz advise`` (see its ``--help``)."""
    # --top and --sort of `list` are not options here, and must not be read as --topic (#283)
    parser.allow_abbrev = False
    parser.add_argument(
        'document', metavar='DOCUMENT', nargs='?',
        help="a --json document of transport_viz to advise on instead of observing ('-' reads "
             'stdin; a JSON Lines file of --watch --json counts by its last document)')
    add_list_arguments(parser, exclude=_DOCTOR_REJECTED + ('--json', '--top'))
    parser.add_argument(
        '--json', action='store_true',
        help='emit the actions as a JSON document of its own (advise_version 1)')
    parser.add_argument(
        '--kind', choices=['xml', 'env', 'container', 'command', 'code'], metavar='KIND',
        help='xml|env|container|command|code: print only the artifacts of this kind, as they '
             'go into a file or a shell; of several alternatives all but the first are '
             'commented out')
    parser.add_argument(
        '--target', choices=['humble', 'jazzy', 'kilted', 'lyrical', 'rolling'],
        metavar='DISTRO',
        help='humble|jazzy|kilted|lyrical|rolling: the ROS 2 distribution of the nodes '
             '(default: $ROS_DISTRO, else the one of the build)')


def advise_argv(args):
    """Translate parsed ``advise`` arguments into transport_viz arguments."""
    argv = ['advise']
    for dest, option, has_value in _ADVISE_OPTIONS:
        value = getattr(args, dest, None)
        if has_value:
            if value is not None:
                argv += [option, _format(value)]
        elif value:
            argv.append(option)
    if args.document is not None:
        argv.append(args.document)
    return argv


def _format(value):
    if isinstance(value, float) and value.is_integer():
        return str(int(value))
    return str(value)


def find_binary():
    """Return the path of transport_viz, or None."""
    override = os.environ.get(BINARY_ENV)
    if override:
        return override
    try:
        from ament_index_python.packages import get_package_prefix
        from ament_index_python.packages import PackageNotFoundError
        try:
            candidate = os.path.join(
                get_package_prefix(BINARY_PACKAGE), 'lib', BINARY_PACKAGE, BINARY_NAME)
            if os.access(candidate, os.X_OK):
                return candidate
        except PackageNotFoundError:
            pass
    except ImportError:
        pass
    return shutil.which(BINARY_NAME)


def rmw_error():
    """Return the message to print instead of running the binary on another RMW, or None."""
    # An unset RMW_IMPLEMENTATION (the distro's default RMW) is left to the binary, which
    # asks the RMW layer itself.
    rmw = os.environ.get('RMW_IMPLEMENTATION')
    if not rmw or rmw in SUPPORTED_RMW:
        return None
    return (f'ros2 transport: RMW is {rmw}; this tool observes Fast DDS and needs '
            'rmw_fastrtps_cpp (set RMW_IMPLEMENTATION=rmw_fastrtps_cpp, see Limitations in '
            'the README)')


def exec_binary(argv):
    """Replace this process with ``transport_viz argv``; returns only on failure."""
    binary = find_binary()
    if binary is None:
        print(
            f"ros2 transport: '{BINARY_NAME}' not found. Build and source the "
            f'{BINARY_PACKAGE} package (see README).', file=sys.stderr)
        return 1
    sys.stdout.flush()
    sys.stderr.flush()
    try:
        os.execv(binary, [binary, *argv])
    except OSError as e:
        print(f'ros2 transport: cannot run {binary}: {e}', file=sys.stderr)
        return 1
