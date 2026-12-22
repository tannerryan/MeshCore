from pathlib import Path

Import("env")

# Select the BSEC archive that matches the nRF52840 hard-float ABI.
bsec_hard = (
    Path(env.subst("$PROJECT_LIBDEPS_DIR"))
    / env.subst("$PIOENV")
    / "BSEC Software Library"
    / "src"
    / "cortex-m4"
    / "fpv4-sp-d16-hard"
)
env.Prepend(LIBPATH=[str(bsec_hard)])
