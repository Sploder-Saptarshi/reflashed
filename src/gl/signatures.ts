// The OpenGL ES functions the player calls: gles2_sigs.json, and reflashed/plat/graphics/gl_extra.json. The C side of the calls
// is made from the same files (reflashed/build/gl_entry_points.py).

/** A C type and a name. */
export type GLParameter = [type: string, name: string];

export interface GLSignature {
  ret: string;
  params: GLParameter[];
}

export type GLSignatures = Record<string, GLSignature>;
