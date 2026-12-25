//! Renderer thread: executes gs::Cmd on an OpenGL ES 3.0 context (EGL window surface).
use crate::gs::*;
use std::collections::HashMap;
use std::ffi::c_void;

type U = u32; type I = i32;
#[cfg_attr(target_os = "android", link(name = "GLESv3"))]
#[cfg_attr(feature = "gl_headless", link(name = "GLESv2"))]
extern "C" {
    fn glCreateShader(t: U) -> U; fn glShaderSource(s: U, n: I, src: *const *const u8, len: *const I); fn glCompileShader(s: U);
    fn glGetShaderiv(s: U, p: U, o: *mut I); fn glGetShaderInfoLog(s: U, n: I, l: *mut I, b: *mut u8);
    fn glCreateProgram() -> U; fn glAttachShader(p: U, s: U); fn glLinkProgram(p: U); fn glGetProgramiv(p: U, n: U, o: *mut I); fn glGetProgramInfoLog(p: U, n: I, l: *mut I, b: *mut u8);
    fn glUseProgram(p: U); fn glGetUniformLocation(p: U, n: *const u8) -> I; fn glUniform1i(l: I, v: I); fn glUniform2f(l: I, a: f32, b: f32); fn glUniform4f(l: I, a: f32, b: f32, c: f32, d: f32);
    fn glGenTextures(n: I, t: *mut U); fn glBindTexture(t: U, i: U); fn glTexImage2D(t: U, l: I, ifmt: I, w: I, h: I, b: I, f: U, ty: U, d: *const c_void); fn glTexParameteri(t: U, p: U, v: I);
    fn glActiveTexture(t: U); fn glDeleteTextures(n: I, t: *const U);
    fn glGenFramebuffers(n: I, f: *mut U); fn glBindFramebuffer(t: U, f: U); fn glFramebufferTexture2D(t: U, a: U, tt: U, tex: U, l: I); fn glFramebufferRenderbuffer(t: U, a: U, rt: U, rb: U);
    fn glGenRenderbuffers(n: I, r: *mut U); fn glBindRenderbuffer(t: U, r: U); fn glRenderbufferStorage(t: U, f: U, w: I, h: I); fn glCheckFramebufferStatus(t: U) -> U;
    fn glViewport(x: I, y: I, w: I, h: I); fn glScissor(x: I, y: I, w: I, h: I); fn glEnable(c: U); fn glDisable(c: U);
    fn glDepthFunc(f: U); fn glDepthMask(m: u8); fn glColorMask(r: u8, g: u8, b: u8, a: u8);
    fn glBlendFuncSeparate(a: U, b: U, c: U, d: U); fn glBlendEquationSeparate(a: U, b: U); fn glBlendColor(r: f32, g: f32, b: f32, a: f32);
    fn glGenBuffers(n: I, b: *mut U); fn glBindBuffer(t: U, b: U); fn glBufferData(t: U, sz: isize, d: *const c_void, u: U);
    fn glEnableVertexAttribArray(i: U); fn glVertexAttribPointer(i: U, n: I, t: U, norm: u8, stride: I, p: *const c_void);
    fn glDrawArrays(m: U, f: I, n: I); fn glClear(m: U); fn glClearColor(r: f32, g: f32, b: f32, a: f32); fn glClearDepthf(d: f32);
    fn glGetError() -> U; fn glGetString(n: U) -> *const u8; fn glReadPixels(x: I, y: I, w: I, h: I, f: U, t: U, d: *mut c_void); fn glFinish();
}
#[cfg_attr(target_os = "android", link(name = "EGL"))]
#[cfg_attr(feature = "gl_headless", link(name = "EGL"))]
extern "C" {
    fn eglGetDisplay(d: *mut c_void) -> *mut c_void; fn eglInitialize(d: *mut c_void, a: *mut I, b: *mut I) -> U;
    fn eglChooseConfig(d: *mut c_void, attr: *const I, cfg: *mut *mut c_void, n: I, num: *mut I) -> U;
    fn eglCreateWindowSurface(d: *mut c_void, c: *mut c_void, w: *mut c_void, a: *const I) -> *mut c_void;
    fn eglCreateContext(d: *mut c_void, c: *mut c_void, s: *mut c_void, a: *const I) -> *mut c_void;
    fn eglMakeCurrent(d: *mut c_void, dr: *mut c_void, rd: *mut c_void, c: *mut c_void) -> U;
    fn eglSwapBuffers(d: *mut c_void, s: *mut c_void) -> U; fn eglSwapInterval(d: *mut c_void, i: I) -> U;
    fn eglBindAPI(a: U) -> U; fn eglCreatePbufferSurface(d: *mut c_void, c: *mut c_void, a: *const I) -> *mut c_void;
    fn eglQuerySurface(d: *mut c_void, s: *mut c_void, a: I, v: *mut I) -> U;
}
#[cfg(target_os = "android")] #[link(name = "android")] extern "C" { fn ANativeWindow_release(w: *mut c_void); }

const TRIANGLES: U = 4; const TEX2D: U = 0x0DE1; const RGBA: U = 0x1908; const UBYTE: U = 0x1401; const FLOAT: U = 0x1406;
const FB: U = 0x8D40; const RB: U = 0x8D41; const CA0: U = 0x8CE0; const DA: U = 0x8D00;

const VS: &str = "#version 300 es\nlayout(location=0) in vec3 aPos; layout(location=1) in vec4 aCol; layout(location=2) in vec3 aST;\nuniform vec2 uInv; out vec4 vCol; out vec3 vST;\nvoid main(){ gl_Position = vec4(aPos.x*uInv.x-1.0, aPos.y*uInv.y-1.0, aPos.z*2.0-1.0, 1.0); vCol=aCol; vST=aST; }\0";
const FS: &str = "#version 300 es\nprecision highp float; precision highp int;\nin vec4 vCol; in vec3 vST; uniform sampler2D uTex;\nuniform int uTme; uniform int uTfx; uniform int uTcc; uniform int uAte; uniform int uAtst; uniform int uAref; uniform vec2 uTS; out vec4 o;\n\
void main(){ vec3 rgb=vCol.rgb; float av=min(vCol.a*2.0,1.0); float a=av;\n\
 if(uTme!=0){ float q=abs(vST.z)<1e-9?1.0:vST.z; vec4 t=texture(uTex, (vST.xy/q)*uTS);\n\
  if(uTfx==0){ rgb=t.rgb*vCol.rgb*2.0; a=(uTcc!=0)?t.a*av:av; }\n\
  else if(uTfx==1){ rgb=t.rgb; a=(uTcc!=0)?t.a:av; }\n\
  else if(uTfx==2){ rgb=t.rgb*vCol.rgb*2.0+av; a=(uTcc!=0)?t.a+av:av; }\n\
  else { rgb=t.rgb*vCol.rgb*2.0+av; a=(uTcc!=0)?t.a:av; } }\n\
 rgb=clamp(rgb,0.0,1.0); a=clamp(a,0.0,1.0);\n\
 if(uAte!=0){ int a8=int(a*128.0+0.5); bool ok=true;\n\
  if(uAtst==0) ok=false; else if(uAtst==1) ok=true; else if(uAtst==2) ok=a8<uAref; else if(uAtst==3) ok=a8<=uAref; else if(uAtst==4) ok=a8==uAref; else if(uAtst==5) ok=a8>=uAref; else if(uAtst==6) ok=a8>uAref; else ok=a8!=uAref;\n\
  if(!ok) discard; }\n\
 o=vec4(rgb,a); }\0";
const BVS: &str = "#version 300 es\nuniform vec4 uR; out vec2 vUV;\nvoid main(){ vec2 p=vec2(float((gl_VertexID<<1)&2), float(gl_VertexID&2)); vec2 n=p*2.0-1.0; gl_Position=vec4(n,0.0,1.0);\n vUV=vec2(mix(uR.x,uR.z,p.x), mix(uR.y,uR.w,1.0-p.y)); }\0";
const BFS: &str = "#version 300 es\nprecision mediump float; in vec2 vUV; uniform sampler2D uTex; out vec4 o; void main(){ o=vec4(texture(uTex,vUV).rgb,1.0); }\0";

struct Surf { tex: U, fbo: U, w: i32, h: i32, pw: i32, ph: i32 }
struct R {
    d: *mut c_void, s: *mut c_void, scale: f32, win_w: i32, win_h: i32,
    prog: U, bprog: U, vbo: U, u: [I; 8], bu: [I; 2], ub: I,
    texs: HashMap<u32, (U, i32, i32)>, surfs: HashMap<u32, Surf>, depth: HashMap<(u32, i32, i32), U>,
    frame: u64, skip: u32, errs: u32, nlog: u32,
    dstat: [u32; 8], nthumb: u32,
}

unsafe fn compile(kind: U, src: &str) -> U {
    let s = glCreateShader(kind); let p = src.as_ptr(); glShaderSource(s, 1, &p, std::ptr::null()); glCompileShader(s);
    let mut ok = 0; glGetShaderiv(s, 0x8B81, &mut ok);
    if ok == 0 { let mut b = [0u8; 1024]; let mut n = 0; glGetShaderInfoLog(s, 1024, &mut n, b.as_mut_ptr()); eprintln!("[gl] shader compile failed: {}", String::from_utf8_lossy(&b[..n.max(0) as usize])); }
    s
}
unsafe fn link(vs: &str, fs: &str) -> U {
    let p = glCreateProgram(); glAttachShader(p, compile(0x8B31, vs)); glAttachShader(p, compile(0x8B30, fs)); glLinkProgram(p);
    let mut ok = 0; glGetProgramiv(p, 0x8B82, &mut ok);
    if ok == 0 { let mut b = [0u8; 1024]; let mut n = 0; glGetProgramInfoLog(p, 1024, &mut n, b.as_mut_ptr()); eprintln!("[gl] link failed: {}", String::from_utf8_lossy(&b[..n.max(0) as usize])); }
    p
}
unsafe fn uni(p: U, n: &str) -> I { let c = format!("{}\0", n); glGetUniformLocation(p, c.as_ptr()) }

impl R {
    unsafe fn surface(&mut self, fbp: u32, w: i32, h: i32) -> (U, i32, i32, i32, i32) {
        let (pw, _ph) = (((w as f32 * self.scale) as i32).max(1), ((h as f32 * self.scale) as i32).max(1));
        let need = match self.surfs.get(&fbp) { Some(s) => s.w != w || s.h < h, None => true };
        if need {
            let h2 = self.surfs.get(&fbp).map(|s| s.h.max(h)).unwrap_or(h);
            let (pw, ph) = (pw, ((h2 as f32 * self.scale) as i32).max(1));
            if let Some(o) = self.surfs.remove(&fbp) { glDeleteTextures(1, &o.tex); }
            let mut t = 0; glGenTextures(1, &mut t); glBindTexture(TEX2D, t);
            glTexImage2D(TEX2D, 0, 0x8058, pw, ph, 0, RGBA, UBYTE, std::ptr::null());
            glTexParameteri(TEX2D, 0x2801, 0x2601); glTexParameteri(TEX2D, 0x2800, 0x2601); glTexParameteri(TEX2D, 0x2802, 0x812F); glTexParameteri(TEX2D, 0x2803, 0x812F);
            let mut f = 0; glGenFramebuffers(1, &mut f); glBindFramebuffer(FB, f); glFramebufferTexture2D(FB, CA0, TEX2D, t, 0);
            glDisable(0x0C11); glColorMask(1, 1, 1, 1); glClearColor(0.0, 0.0, 0.0, 0.0); glClear(0x4000);
            let fs = glCheckFramebufferStatus(FB); eprintln!("[gl] new surface fbp={} {}x{} (gs {}x{}) fbo status={:x}", fbp, pw, ph, w, h2, fs);
            self.surfs.insert(fbp, Surf { tex: t, fbo: f, w, h: h2, pw, ph });
        }
        let s = &self.surfs[&fbp]; (s.fbo, s.pw, s.ph, s.w, s.h)
    }

    unsafe fn depth_rb(&mut self, zbp: u32, pw: i32, ph: i32) -> U {
        if let Some(&r) = self.depth.get(&(zbp, pw, ph)) { return r; }
        let mut r = 0; glGenRenderbuffers(1, &mut r); glBindRenderbuffer(RB, r); glRenderbufferStorage(RB, 0x81A6, pw, ph);
        self.depth.insert((zbp, pw, ph), r); r
    }

    unsafe fn draw(&mut self, b: &Batch) {
        let st = &b.st;
        let (fbo, pw, ph, gw, gh) = self.surface(st.fbp, (st.fbw * 64) as i32, st.height as i32);
        glBindFramebuffer(FB, fbo);
        if self.nlog < 6 { self.nlog += 1; eprintln!("[gl] draw verts={} fbp={} fbw={} zbp={} ztst={} zte={} abe={} tex={:?} tfx={} ate={} scis={:?}", b.verts.len(), st.fbp, st.fbw, st.zbp, st.ztst, st.zte, st.abe, st.tex, st.tfx, st.ate, st.scis); }
        let rb = self.depth_rb(st.zbp, pw, ph); glFramebufferRenderbuffer(FB, DA, RB, rb);
        if self.nlog < 6 && self.nlog > 0 { let fs = glCheckFramebufferStatus(FB); eprintln!("[gl] fbo+depth status={:x}", fs); }
        glViewport(0, 0, pw, ph);
        glEnable(0x0C11);
        let sc = self.scale; let (x0, y0, x1, y1) = (st.scis[0], st.scis[1], st.scis[2], st.scis[3]);
        glScissor((x0 as f32 * sc) as i32, (y0 as f32 * sc) as i32, (((x1 - x0 + 1) as f32 * sc) as i32).max(0), (((y1 - y0 + 1) as f32 * sc) as i32).max(0));
        glEnable(0x0B71);
        let func = if !st.zte { 0x207 } else { match st.ztst { 0 => 0x200, 1 => 0x207, 2 => 0x206, _ => 0x204 } };
        glDepthFunc(func); glDepthMask(if st.zmask { 0 } else { 1 });
        // alpha test NEVER with AFAIL != KEEP: every fragment "fails" but still writes part of the buffers
        let never_fail = st.ate && st.atst == 0 && st.afail != 0;
        let (mut cmk, mut zoff) = (st.fbmask, st.zmask);
        if never_fail { match st.afail { 1 => { zoff = true; } 2 => { cmk = 0xffffffff; } _ => { zoff = true; cmk |= 0xff000000; } } }
        if never_fail { glDepthMask(if zoff { 0 } else { 1 }); }
        let m = cmk; glColorMask((m & 0xff != 0xff) as u8, (m & 0xff00 != 0xff00) as u8, (m & 0xff0000 != 0xff0000) as u8, (m & 0xff000000 != 0xff000000) as u8);
        if st.abe {
            let al = st.alpha; let (a, bb, c, d) = ((al & 3) as u32, ((al >> 2) & 3) as u32, ((al >> 4) & 3) as u32, ((al >> 6) & 3) as u32); let fix = ((al >> 32) & 0xff) as f32 / 128.0;
            // factor for C: 0 As, 1 Ad, 2 FIX
            let (cf, cf_inv) = match c { 0 => (0x302, 0x303), 1 => (0x304, 0x305), _ => (0x8003, 0x8004) };
            // A,B,D: 0 Cs, 1 Cd, 2 zero
            let (eq, sf, df) = match (a, bb, d) {
                (0, 1, 1) => (0x8006, cf, cf_inv), (0, 2, 1) => (0x8006, cf, 1), (0, 2, 2) => (0x8006, cf, 0),
                (1, 0, 0) => (0x8006, cf_inv, cf), (1, 2, 0) => (0x8006, 1, cf), (0, 1, 2) => (0x800A, cf, cf),
                (2, 0, 1) => (0x800B, cf, 1), (1, 0, 1) => (0x800B, cf, 1), _ => (0x8006, 0x302, 0x303),
            };
            glEnable(0x0BE2); glBlendEquationSeparate(eq, 0x8006); glBlendFuncSeparate(sf, df, 1, 0); glBlendColor(0.0, 0.0, 0.0, fix.min(1.0));
        } else { glDisable(0x0BE2); }
        glUseProgram(self.prog);
        glUniform2f(self.u[0], 2.0 / gw as f32, 2.0 / gh as f32);
        let (mut tme, mut ts) = (0, (1.0f32, 1.0f32));
        glActiveTexture(0x84C0);
        match st.tex {
            TexSel::Data(id) => if let Some(&(t, _, _)) = self.texs.get(&id) { glBindTexture(TEX2D, t); tme = 1; },
            TexSel::Surf { fbp, tw, th, .. } => if fbp != st.fbp { if let Some(s) = self.surfs.get(&fbp) { glBindTexture(TEX2D, s.tex); tme = 1; ts = (tw as f32 / s.w as f32, th as f32 / s.h as f32); } },
            TexSel::None => {}
        }
        if tme != 0 {
            let wrap = |m: u32| if m == 0 { 0x2901 } else { 0x812F };
            let f = if st.linear { 0x2601 } else { 0x2600 };
            glTexParameteri(TEX2D, 0x2800, f); glTexParameteri(TEX2D, 0x2801, f); glTexParameteri(TEX2D, 0x2802, wrap(st.wms)); glTexParameteri(TEX2D, 0x2803, wrap(st.wmt));
        }
        self.dstat[0] += 1; self.dstat[1] += b.verts.len() as u32; if tme != 0 { self.dstat[2] += 1; } else if !matches!(st.tex, TexSel::None) { self.dstat[3] += 1; } if st.abe { self.dstat[4] += 1; } if never_fail { self.dstat[5] += 1; } if st.fbp != 0 { self.dstat[6] += 1; }
        glUniform1i(self.u[1], tme); glUniform1i(self.u[2], st.tfx as I); glUniform1i(self.u[3], st.tcc as I); glUniform1i(self.u[4], (st.ate && !never_fail) as I);
        glUniform1i(self.u[5], st.atst as I); glUniform1i(self.u[6], st.aref as I); glUniform2f(self.u[7], ts.0, ts.1);
        glBindBuffer(0x8892, self.vbo);
        glBufferData(0x8892, (b.verts.len() * std::mem::size_of::<GlVert>()) as isize, b.verts.as_ptr() as *const c_void, 0x88E0);
        let stride = std::mem::size_of::<GlVert>() as I;
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, FLOAT, 0, stride, 0 as *const c_void);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, UBYTE, 1, stride, 12 as *const c_void);
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 3, FLOAT, 0, stride, 16 as *const c_void);
        glDrawArrays(TRIANGLES, 0, b.verts.len() as I);
        if self.errs < 5 { let e = glGetError(); if e != 0 { self.errs += 1; eprintln!("[gl] error {:x} after draw (verts={} tex={:?})", e, b.verts.len(), st.tex); } }
    }

    unsafe fn present(&mut self, p: &PresentInfo) {
        self.frame += 1;
        if self.skip > 0 && self.frame % (self.skip as u64 + 1) != 0 { return; }
        glBindFramebuffer(FB, 0); glDisable(0x0C11); glDisable(0x0B71); glDisable(0x0BE2); glColorMask(1, 1, 1, 1);
        glViewport(0, 0, self.win_w, self.win_h); glClearColor(0.0, 0.0, 0.0, 1.0); glClear(0x4000);
        let (tex, tw, th) = if let Some(id) = p.data { match self.texs.get(&id) { Some(&(t, w, h)) => (t, w, h), None => (0, 0, 0) } }
            else { match self.surfs.get(&p.fbp) { Some(s) => (s.tex, s.w, s.h), None => (0, 0, 0) } };
        if tex != 0 {
            // 4:3 letterbox
            let (ww, wh) = (self.win_w, self.win_h); let (mut vw, mut vh) = (ww, ww * 3 / 4); if vh > wh { vh = wh; vw = wh * 4 / 3; }
            glViewport((ww - vw) / 2, (wh - vh) / 2, vw, vh);
            glUseProgram(self.bprog); glActiveTexture(0x84C0); glBindTexture(TEX2D, tex);
            glTexParameteri(TEX2D, 0x2800, 0x2601); glTexParameteri(TEX2D, 0x2801, 0x2601);
            glUniform4f(self.bu[0], p.dbx as f32 / tw as f32, p.dby as f32 / th as f32, (p.dbx + p.w) as f32 / tw as f32, (p.dby + p.h) as f32 / th as f32);
            glUniform1i(self.bu[1], 0);
            glDrawArrays(TRIANGLES, 0, 3);
        }
        if self.frame % 240 == 0 && self.nthumb < 40 { self.nthumb += 1; self.thumb(p); }
        #[cfg(feature = "gl_headless")] if self.frame % 30 == 0 { self.dump(); }
        #[cfg(feature = "gl_headless")] if self.frame % 150 == 0 { for (fbp, sf) in self.surfs.iter() {
            glBindFramebuffer(FB, sf.fbo); let (w, h) = (sf.pw, sf.ph); let mut px = vec![0u8; (w * h * 4) as usize];
            glReadPixels(0, 0, w, h, RGBA, UBYTE, px.as_mut_ptr() as *mut c_void);
            let mut out = format!("P6\n{} {}\n255\n", w, h).into_bytes();
            for y in (0..h).rev() { for x in 0..w { let o = ((y * w + x) * 4) as usize; out.extend_from_slice(&px[o..o + 3]); } }
            let dir = std::env::var("PS2_SHOTS").unwrap_or("/tmp/shots".into());
            let _ = std::fs::write(format!("{}/s{:05}_fbp{}.ppm", dir, self.frame, fbp), out); }
            glBindFramebuffer(FB, 0); }
        eglSwapBuffers(self.d, self.s);
    }

    /// diagnostics: draw statistics since the last call + a 48x20 luminance thumbnail of the presented image
    unsafe fn thumb(&mut self, p: &PresentInfo) {
        let (w, h) = (self.win_w, self.win_h); let mut px = vec![0u8; (w * h * 4) as usize];
        glBindFramebuffer(FB, 0); glReadPixels(0, 0, w, h, RGBA, UBYTE, px.as_mut_ptr() as *mut c_void);
        let (mut sr, mut sg, mut sb, mut mx) = (0u64, 0u64, 0u64, 0u32);
        let n = (w * h) as u64; for i in 0..(w * h) as usize { let o = i * 4; sr += px[o] as u64; sg += px[o + 1] as u64; sb += px[o + 2] as u64; mx = mx.max(px[o] as u32 + px[o + 1] as u32 + px[o + 2] as u32); }
        eprintln!("[diag] present#{} src={} fbp={} data={:?} {}x{}@{},{} avg rgb=({},{},{}) max={}; draws={} verts={} tex={} texMissing={} blend={} neverFail={} offscreen={} surfs={} texs={}",
            self.frame, if p.data.is_some() { "data" } else { "surf" }, p.fbp, p.data, p.w, p.h, p.dbx, p.dby, sr / n, sg / n, sb / n, mx / 3, self.dstat[0], self.dstat[1], self.dstat[2], self.dstat[3], self.dstat[4], self.dstat[5], self.dstat[6], self.surfs.len(), self.texs.len());
        self.dstat = [0; 8];
        if mx > 0 { let ramp = b" .:-=+*#%@"; let (cw, ch) = (48, 20);
            for cy in 0..ch { let mut line = String::new(); for cx in 0..cw { let (x0, x1) = (cx * w / cw, (cx + 1) * w / cw); let (y0, y1) = (cy * h / ch, (cy + 1) * h / ch); let mut acc = 0u64; let mut c = 0u64;
                let mut y = y0; while y < y1 { let mut x = x0; while x < x1 { let o = (((h - 1 - y) * w + x) * 4) as usize; acc += px[o] as u64 + px[o + 1] as u64 + px[o + 2] as u64; c += 3; x += 7; } y += 7; }
                let l = if c > 0 { (acc / c) as usize } else { 0 }; line.push(ramp[(l * 9 / 255).min(9)] as char); }
                eprintln!("[thumb] {}", line); } }
    }

    #[cfg(feature = "gl_headless")]
    unsafe fn dump(&self) {
        let (w, h) = (self.win_w, self.win_h); let mut px = vec![0u8; (w * h * 4) as usize];
        glReadPixels(0, 0, w, h, RGBA, UBYTE, px.as_mut_ptr() as *mut c_void);
        let mut out = format!("P6\n{} {}\n255\n", w, h).into_bytes();
        for y in (0..h).rev() { for x in 0..w { let o = ((y * w + x) * 4) as usize; out.extend_from_slice(&px[o..o + 3]); } }
        let dir = std::env::var("PS2_SHOTS").unwrap_or("/tmp/shots".into()); let _ = std::fs::create_dir_all(&dir);
        let _ = std::fs::write(format!("{}/f{:05}.ppm", dir, self.frame), out);
    }

    unsafe fn exec(&mut self, c: Cmd) {
        match c {
            Cmd::NewTex { id, w, h, data } => {
                let mut t = 0; glGenTextures(1, &mut t); glBindTexture(TEX2D, t);
                glTexImage2D(TEX2D, 0, 0x8058, w as I, h as I, 0, RGBA, UBYTE, data.as_ptr() as *const c_void);
                glTexParameteri(TEX2D, 0x2801, 0x2600); glTexParameteri(TEX2D, 0x2800, 0x2600);
                self.texs.insert(id, (t, w as i32, h as i32));
            }
            Cmd::FreeTex(id) => { if let Some((t, _, _)) = self.texs.remove(&id) { glDeleteTextures(1, &t); } }
            Cmd::Draw(b) => self.draw(&b),
            Cmd::Present(p) => { self.present(&p); PRESENTS.fetch_sub(1, std::sync::atomic::Ordering::Relaxed); }
        }
    }
}

pub unsafe fn render_thread(win: *mut c_void, scale: f32, frameskip: u32, running: &'static dyn Fn() -> bool) {
    let d = eglGetDisplay(std::ptr::null_mut()); eglInitialize(d, std::ptr::null_mut(), std::ptr::null_mut());
    eglBindAPI(0x30A0);
    #[cfg(feature = "gl_headless")] let ca = [0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3033, 1, 0x3040, 0x40, 0x3038];
    #[cfg(not(feature = "gl_headless"))] let ca = [0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3040, 0x40, 0x3038];
    let mut cfg: *mut c_void = std::ptr::null_mut(); let mut n = 0; eglChooseConfig(d, ca.as_ptr(), &mut cfg, 1, &mut n);
    #[cfg(feature = "gl_headless")] let s = eglCreatePbufferSurface(d, cfg, [0x3057, 1576, 0x3056, 720, 0x3038].as_ptr());
    #[cfg(not(feature = "gl_headless"))] let s = eglCreateWindowSurface(d, cfg, win, std::ptr::null());
    let cx = eglCreateContext(d, cfg, std::ptr::null_mut(), [0x3098, 3, 0x3038].as_ptr());
    eglMakeCurrent(d, s, s, cx); eglSwapInterval(d, 1);
    let (mut ww, mut wh) = (0, 0); eglQuerySurface(d, s, 0x3057, &mut ww); eglQuerySurface(d, s, 0x3056, &mut wh);
    let gs_ = |n: U| { let p = glGetString(n); if p.is_null() { String::new() } else { std::ffi::CStr::from_ptr(p as *const _).to_string_lossy().into_owned() } };
    eprintln!("[gl] context ready, window {}x{}, scale {}; {} | {} | {}", ww, wh, scale, gs_(0x1F00), gs_(0x1F01), gs_(0x1F02));
    let prog = link(VS, FS); let bprog = link(BVS, BFS);
    let mut vbo = 0; glGenBuffers(1, &mut vbo);
    let u = [uni(prog, "uInv"), uni(prog, "uTme"), uni(prog, "uTfx"), uni(prog, "uTcc"), uni(prog, "uAte"), uni(prog, "uAtst"), uni(prog, "uAref"), uni(prog, "uTS")];
    glUseProgram(prog); glUniform1i(uni(prog, "uTex"), 0);
    let bu = [uni(bprog, "uR"), uni(bprog, "uTex")];
    let mut r = R { d, s, scale: scale.clamp(0.25, 2.0), win_w: ww, win_h: wh, prog, bprog, vbo, u, bu, ub: 0, texs: HashMap::new(), surfs: HashMap::new(), depth: HashMap::new(), frame: 0, skip: frameskip.min(3), errs: 0, nlog: 0, dstat: [0; 8], nthumb: 0 };
    let mut idle = 0u32;
    while running() {
        let c = { let mut q = Q.lock().unwrap(); if q.is_empty() { let (g, _) = QCV.wait_timeout(q, std::time::Duration::from_millis(50)).unwrap(); q = g; } q.pop_front() };
        match c {
            Some(c) => { idle = 0; r.exec(c); }
            None => { idle += 1; if idle == 4 && r.frame == 0 { // nothing drawn yet: show we are alive
                glBindFramebuffer(FB, 0); glViewport(0, 0, r.win_w, r.win_h); let t = (crate::sys::VBLANKS as f32 * 0.02).sin() * 0.5 + 0.5; glClearColor(0.05, 0.05 + 0.2 * t, 0.15, 1.0); glClear(0x4000); eglSwapBuffers(d, s); idle = 0; } }
        }
    }
    #[cfg(target_os = "android")] ANativeWindow_release(win);
}
