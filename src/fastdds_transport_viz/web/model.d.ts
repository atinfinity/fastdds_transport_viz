// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// Types of the part of model.js that the Foxglove extension imports (foxglove/, #313).
// The document is loosely typed: what model.js reads of it is checked at run time.

declare namespace TransportVizModel {
  type Document = Record<string, any>;
  type Topic = Record<string, any>;
  type Pair = Record<string, any>;
  type Endpoint = Record<string, any>;

  interface ModelPair {
    id: string;
    topic: Topic;
    pair: Pair;
    writer: Endpoint | undefined;
    reader: Endpoint | undefined;
    writerNode: string;
    readerNode: string;
  }

  interface Model {
    pairs: ModelPair[];
  }

  type Level = 'ok' | 'likely' | 'warning' | 'error';

  interface Finding {
    severity: string;
    code: string;
    sentence: string;
  }

  interface PairVerdict {
    level: Level;
    phrase: string;
    findings: Finding[];
    notes: string[];
  }
}

declare const TransportVizModel: {
  normalizeDocument(doc: TransportVizModel.Document): TransportVizModel.Document;
  buildModel(doc: TransportVizModel.Document): TransportVizModel.Model;
  isInternalTopic(topic: TransportVizModel.Topic): boolean;
  measuredText(measured: unknown, reasons?: unknown): string;
  codeSentence(code: string, doc: TransportVizModel.Document): string;
  pairVerdict(pair: TransportVizModel.Pair, doc: TransportVizModel.Document): TransportVizModel.PairVerdict;
  verdictText(verdict: TransportVizModel.PairVerdict): string;
};

export = TransportVizModel;
