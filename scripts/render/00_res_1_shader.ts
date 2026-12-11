interface ShaderHandle { name: string; id: number; valid: boolean; }

const ShaderDatabase = {
    _shaders: new Map<string, ShaderHandle>(),
    _initialized: false,

    get(name: string): ShaderHandle | null {

        return this._shaders.get(name) || null;
    },

    init(): void {
        if (this._initialized) return;
        this._initialized = true;

        this._shaders.set('Standard', { name: 'Standard', id: -1, valid: false });
        this._shaders.set('Landform', { name: 'Landform', id: -1, valid: false });
        this._shaders.set('Transparent', { name: 'Transparent', id: -1, valid: false });
        this._shaders.set('Cutout', { name: 'Cutout', id: -1, valid: false });
        this._shaders.set('CutoutComplex', { name: 'CutoutComplex', id: -1, valid: false });
        this._shaders.set('MetaOverlay', { name: 'MetaOverlay', id: -1, valid: false });
        this._shaders.set('EdgeDetect', { name: 'EdgeDetect', id: -1, valid: false });
        this._shaders.set('SunShadow', { name: 'SunShadow', id: -1, valid: false });
        this._shaders.set('SunShadowFade', { name: 'SunShadowFade', id: -1, valid: false });
    }
};

globalThis.ShaderDatabase = ShaderDatabase;
