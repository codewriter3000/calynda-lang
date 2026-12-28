import { checkSource } from '../compiler';
import { DiagnosticReport, fromCompilerDiagnostic } from '../analyzer/diagnostics';

export interface ValidateInput {
  code: string;
  filename?: string;
  target?: string;
}

export interface ValidateResult {
  valid: boolean;
  errors: string[];
  warnings: string[];
  info: string[];
  errorDetails: DiagnosticReport[];
  warningDetails: DiagnosticReport[];
  infoDetails: DiagnosticReport[];
}

/** Valid means the compiler accepts the program and can generate code for it. */
export function validateCode(input: ValidateInput): ValidateResult {
  const checked = checkSource(input.code, { target: input.target });
  const reports = checked.diagnostics.map(fromCompilerDiagnostic);
  const errorDetails = reports.filter(r => r.severity === 'error');
  const warningDetails = reports.filter(r => r.severity === 'warning');
  const infoDetails = reports.filter(r => r.severity === 'info');

  return {
    valid: checked.ok,
    errors: errorDetails.map(d => d.formatted),
    warnings: warningDetails.map(d => d.formatted),
    info: infoDetails.map(d => d.formatted),
    errorDetails,
    warningDetails,
    infoDetails,
  };
}
