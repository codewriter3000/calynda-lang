import { findDiagnosticDocs, formatDiagnosticDoc } from '../knowledge/diagnostics';
import { CompilerDiagnostic } from '../compiler';

export type DiagnosticSeverity = 'error' | 'warning' | 'info';

export interface DiagnosticCatalogMatch {
  key: string;
  title: string;
  kind: string;
  explanation: string;
}

export interface Diagnostic {
  severity: DiagnosticSeverity;
  message: string;
  line: number;
  column: number;
  endLine?: number;
  endColumn?: number;
  /** The compiler stage that reported it: parse, semantic, type, codegen... */
  stage?: string;
  /** A second location the message refers to, such as a declaration. */
  related?: { line: number; column: number };
}

export interface DiagnosticReport extends Diagnostic {
  formatted: string;
  catalogMatches: DiagnosticCatalogMatch[];
}

export function formatDiagnostic(d: Diagnostic): string {
  const loc = d.line > 0 ? `${d.line}:${d.column}: ` : '';
  return `[${d.severity.toUpperCase()}] ${loc}${d.message}`;
}

export function buildDiagnosticReport(d: Diagnostic): DiagnosticReport {
  const formatted = formatDiagnostic(d);
  const catalogMatches = findDiagnosticDocs(`${d.message} ${formatted}`).map(doc => ({
    key: doc.key,
    title: doc.title,
    kind: doc.kind,
    explanation: formatDiagnosticDoc(doc),
  }));

  return {
    ...d,
    formatted,
    catalogMatches,
  };
}

/** A compiler diagnostic in this server's shape. Advisories and notes are 'info'. */
export function fromCompilerDiagnostic(d: CompilerDiagnostic): DiagnosticReport {
  const severity: DiagnosticSeverity =
    d.severity === 'error' ? 'error' : d.severity === 'warning' ? 'warning' : 'info';

  return buildDiagnosticReport({
    severity,
    message: d.message,
    line: d.line ?? 0,
    column: d.column ?? 0,
    ...(d.line !== undefined ? { endLine: d.line } : {}),
    ...(d.endColumn !== undefined ? { endColumn: d.endColumn } : {}),
    ...(d.stage !== undefined ? { stage: d.stage } : {}),
    ...(d.related !== undefined ? { related: d.related } : {}),
  });
}
