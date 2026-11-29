// Pre-script: keep only the analyzers the recompiler needs (function starts and
// bodies, jump tables, vtables, SEH, tail calls) and turn off the slow ones
// whose output it never reads (parameter recovery, stack frames, FID, strings).
//@category Recomp

import ghidra.app.script.GhidraScript;

public class FastRecompAnalysis extends GhidraScript {
  private void off(String name) {
    try {
      setAnalysisOption(currentProgram, name, "false");
      println("off: " + name);
    } catch (Exception e) {
      println("skip (not found): " + name);
    }
  }

  @Override
  protected void run() throws Exception {
    off("Decompiler Parameter ID");
    off("Stack");
    off("Call Convention ID");
    off("Function ID");
    off("Library Identification");
    off("ASCII Strings");
    off("Embedded Media");
    off("Variadic Function Signature Override");
    off("Apply Data Archives");
    off("WindowsResourceReference");
    off("PDB Universal");
    off("PDB MSDIA");
    off("Condense Filler Bytes");
    off("Call-Fixup Installer");
  }
}
