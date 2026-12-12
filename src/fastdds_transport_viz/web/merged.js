// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Pure functions for the merged multi-host document (transport_viz_hosts.schema.json,
// merged_schema_version 1): the hosts band, the rows of the Merged table and the data of its
// side panel. No DOM, no dependency. A script and not a module: the page opens from file://.

(function (root) {
  'use strict';

  const KNOWN_STATES = ['connected', 'stale', 'unreachable', 'incompatible'];
  const KNOWN_FLAGS = ['views-disagree', 'one-sided', 'ambiguous'];

  function isMerged(doc) {
    return !!doc && typeof doc === 'object' && doc.merged_schema_version === 1 &&
      Array.isArray(doc.hosts) && Array.isArray(doc.pairs);
  }

  function ms(ns) {
    return (ns / 1e6).toFixed(1);
  }

  // `+1.2 ms ± 0.4 ms`; '' when the host has no clock estimate.
  function clockText(clock) {
    if (!clock || typeof clock.offset_ns !== 'number') return '';
    const off = clock.offset_ns;
    const sign = off < 0 ? '-' : '+';
    let text = sign + ms(Math.abs(off)) + ' ms';
    if (typeof clock.error_ns === 'number') text += ' ± ' + ms(clock.error_ns) + ' ms';
    return text;
  }

  function hostChip(h) {
    const state = typeof h.state === 'string' ? h.state : 'unknown';
    const parts = [h.name && h.name !== h.id ? h.id + ' (' + h.name + ')' : h.id];
    parts.push('state: ' + state);
    if (h.key) parts.push('URL: ' + h.key);
    if (h.error) parts.push('error: ' + h.error);
    return {
      id: h.id,
      state,
      knownState: KNOWN_STATES.includes(state),
      clock: clockText(h.clock),
      title: parts.join('\n'),
      error: h.error || null,
      hasDocument: !!(h.document && typeof h.document === 'object'),
    };
  }

  function hostBand(doc) {
    if (!isMerged(doc)) return { hosts: [], warnings: [] };
    return {
      hosts: doc.hosts.map(hostChip),
      warnings: (Array.isArray(doc.warnings) ? doc.warnings : []).map((w) => ({
        code: w.code,
        hosts: Array.isArray(w.hosts) ? w.hosts.slice() : [],
        detail: w.detail || '',
        title: w.detail || w.code,
        text: w.code + (Array.isArray(w.hosts) && w.hosts.length ? ' (' + w.hosts.join(', ') + ')' : ''),
      })),
    };
  }

  function participantOf(doc, endpoint) {
    const prefix = String(endpoint).split('|')[0];
    return (doc.participants || []).find((p) => p.guid_prefix === prefix) || null;
  }

  function endView(doc, endpoint, owner) {
    const p = participantOf(doc, endpoint);
    return {
      endpoint,
      prefix: String(endpoint).split('|')[0],
      owner: owner == null ? null : owner,
      ownership: p ? p.ownership : null,
      claimed_by: p && Array.isArray(p.claimed_by) ? p.claimed_by.slice() : [],
      host_id: p ? p.host_id : null,
    };
  }

  function transportText(pair) {
    const views = Array.isArray(pair.views) ? pair.views : [];
    if (pair.authority != null) {
      const v = views.find((x) => x.host === pair.authority);
      if (v) return v.transport;
    }
    return views.map((v) => v.transport).join(' / ');
  }

  // Node names of each host's own document: by endpoint guid, else (service endpoints carry
  // no node) by the node of another endpoint of the same participant, as model.js does.
  function nodeIndex(doc) {
    const byHost = new Map();
    for (const h of doc.hosts) {
      const guid = new Map();
      const prefix = new Map();
      const topics = h.document && Array.isArray(h.document.topics) ? h.document.topics : [];
      for (const t of topics) {
        for (const ep of [].concat(t.writers || [], t.readers || [])) {
          if (!ep || !ep.node) continue;
          if (ep.guid) guid.set(ep.guid, ep.node);
          if (ep.participant_guid_prefix) prefix.set(ep.participant_guid_prefix, ep.node);
        }
      }
      byHost.set(h.id, { guid, prefix });
    }
    return byHost;
  }

  function resolveNode(doc, index, endpoint, owner) {
    const order = [];
    if (owner != null && index.has(owner)) order.push(owner);
    for (const h of doc.hosts) if (h.id !== owner) order.push(h.id);
    const pre = String(endpoint).split('|')[0];
    for (const id of order) if (index.get(id).guid.has(endpoint)) return index.get(id).guid.get(endpoint);
    for (const id of order) if (index.get(id).prefix.has(pre)) return index.get(id).prefix.get(pre);
    return null;
  }

  function mergedRows(doc) {
    if (!isMerged(doc)) return [];
    const nodes = nodeIndex(doc);
    return doc.pairs.map((p, index) => {
      const flags = Array.isArray(p.flags) ? p.flags.slice() : [];
      const views = (Array.isArray(p.views) ? p.views : []).map((v) => ({
        host: v.host,
        transport: v.transport,
        confidence: v.confidence,
        problem_codes: Array.isArray(v.problem_codes) ? v.problem_codes.slice() : [],
        authority: v.host === p.authority,
      }));
      return {
        index,
        topic: p.topic,
        writer: p.writer,
        writerNode: resolveNode(doc, nodes, p.writer, p.writer_owner),
        readerNode: resolveNode(doc, nodes, p.reader, p.reader_owner),
        writerOwner: p.writer_owner == null ? '' : p.writer_owner,
        reader: p.reader,
        readerOwner: p.reader_owner == null ? '' : p.reader_owner,
        transport: transportText(p),
        authority: p.authority == null ? null : p.authority,
        seenBy: Array.isArray(p.seen_by) ? p.seen_by.slice() : [],
        flags,
        // every flag is a warning (one-sided even when a transport is shown); unknown ones too
        warn: flags.length > 0,
        unknownFlags: flags.filter((f) => !KNOWN_FLAGS.includes(f)),
        domain: p.domain,
        views,
        writerEnd: endView(doc, p.writer, p.writer_owner),
        readerEnd: endView(doc, p.reader, p.reader_owner),
      };
    });
  }

  // The agent's own single-host document, to hand to the existing views; null if there is none.
  function hostDocument(doc, id) {
    if (!isMerged(doc)) return null;
    const h = doc.hosts.find((x) => x.id === id);
    return h && h.document && typeof h.document === 'object' ? h.document : null;
  }

  const api = { isMerged, hostBand, mergedRows, hostDocument, clockText, KNOWN_STATES, KNOWN_FLAGS };
  root.TRANSPORT_VIZ_MERGED = api;
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
})(typeof globalThis !== 'undefined' ? globalThis : this);
