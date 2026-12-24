fn main() {
    // generated EE code (C) + CPU state
    let gen = std::env::var("PS2_GEN").unwrap_or("../recomp/gen".into());
    let mut b = cc::Build::new();
    b.include("csrc").include(&gen).warnings(false).flag_if_supported("-fno-strict-aliasing");
    let opt = std::env::var("PS2_OPT").unwrap_or_else(|_| if std::env::var("PROFILE").unwrap_or_default()=="release" {"2".into()} else {"0".into()});
    b.opt_level_str(&opt);
    for e in std::fs::read_dir(&gen).unwrap() {
        let p = e.unwrap().path();
        if p.extension().map(|x| x == "c").unwrap_or(false) { b.file(p); println!("cargo:rerun-if-changed={}", b.get_compiler().path().display()); }
    }
    b.file("csrc/state.c");
    b.compile("ee");
    println!("cargo:rerun-if-changed=csrc");
    println!("cargo:rerun-if-env-changed=PS2_GEN");
}
