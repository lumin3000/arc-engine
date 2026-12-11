
class Vector2 { declare x: number; declare y: number;
    constructor(x = 0, y = 0) {
        this.x = x;
        this.y = y;
    }

    static get zero() { return new Vector2(0, 0); }
    static get one() { return new Vector2(1, 1); }

    add(other: { x: number; y: number }) { return new Vector2(this.x + other.x, this.y + other.y); }
    sub(other: { x: number; y: number }) { return new Vector2(this.x - other.x, this.y - other.y); }
    mul(scalar: number) { return new Vector2(this.x * scalar, this.y * scalar); }

    get magnitude() { return Math.sqrt(this.x * this.x + this.y * this.y); }

    equals(other: { x: number; y: number } | null | undefined) {
        return other && this.x === other.x && this.y === other.y;
    }

    toString() { return `(${this.x}, ${this.y})`; }
}

class Color { declare r: number; declare g: number; declare b: number; declare a: number;
    constructor(r = 0, g = 0, b = 0, a = 1) {
        this.r = r;
        this.g = g;
        this.b = b;
        this.a = a;
    }

    static get white() { return new Color(1, 1, 1, 1); }
    static get black() { return new Color(0, 0, 0, 1); }
    static get gray() { return new Color(0.5, 0.5, 0.5, 1); }
    static get clear() { return new Color(0, 0, 0, 0); }
    static get red() { return new Color(1, 0, 0, 1); }
    static get green() { return new Color(0, 1, 0, 1); }
    static get blue() { return new Color(0, 0, 1, 1); }

    toArray() { return [this.r, this.g, this.b, this.a]; }

    toMu() {
        return [
            Math.floor(Math.max(0, Math.min(1, this.r)) * 255),
            Math.floor(Math.max(0, Math.min(1, this.g)) * 255),
            Math.floor(Math.max(0, Math.min(1, this.b)) * 255),
            Math.floor(Math.max(0, Math.min(1, this.a)) * 255)
        ];
    }

    equals(other: { r: number; g: number; b: number; a: number } | null | undefined) {
        return other && this.r === other.r && this.g === other.g &&
            this.b === other.b && this.a === other.a;
    }

    toString() { return `RGBA(${this.r}, ${this.g}, ${this.b}, ${this.a})`; }
}

class Rect { declare x: number; declare y: number; declare width: number; declare height: number;
    constructor(x = 0, y = 0, width = 0, height = 0) {
        this.x = x;
        this.y = y;
        this.width = width;
        this.height = height;
    }

    get xMin() { return this.x; }
    set xMin(value) { this.width += this.x - value; this.x = value; }

    get yMin() { return this.y; }
    set yMin(value) { this.height += this.y - value; this.y = value; }

    get xMax() { return this.x + this.width; }
    set xMax(value) { this.width = value - this.x; }

    get yMax() { return this.y + this.height; }
    set yMax(value) { this.height = value - this.y; }

    get center() {
        return new Vector2(this.x + this.width / 2, this.y + this.height / 2);
    }
    set center(value) {
        this.x = value.x - this.width / 2;
        this.y = value.y - this.height / 2;
    }

    get position() { return new Vector2(this.x, this.y); }
    set position(value) { this.x = value.x; this.y = value.y; }

    get size() { return new Vector2(this.width, this.height); }
    set size(value) { this.width = value.x; this.height = value.y; }

    Contains(point: { x: number; y: number }) {
        return point.x >= this.x && point.x < this.xMax &&
            point.y >= this.y && point.y < this.yMax;
    }

    Overlaps(other: Rect) {
        return this.xMax > other.x && this.x < other.xMax &&
            this.yMax > other.y && this.y < other.yMax;
    }

    ContractedBy(margin: number) {
        return new Rect(this.x + margin, this.y + margin,
            this.width - margin * 2, this.height - margin * 2);
    }

    ExpandedBy(margin: number) {
        return new Rect(this.x - margin, this.y - margin,
            this.width + margin * 2, this.height + margin * 2);
    }

    AtZero() {
        return new Rect(0, 0, this.width, this.height);
    }

    LeftPart(pct: number) {
        return new Rect(this.x, this.y, this.width * pct, this.height);
    }

    RightPart(pct: number) {
        const w = this.width * pct;
        return new Rect(this.x + this.width - w, this.y, w, this.height);
    }

    TopPart(pct: number) {
        return new Rect(this.x, this.y, this.width, this.height * pct);
    }

    BottomPart(pct: number) {
        const h = this.height * pct;
        return new Rect(this.x, this.y + this.height - h, this.width, h);
    }

    LeftHalf() { return this.LeftPart(0.5); }
    RightHalf() { return this.RightPart(0.5); }
    TopHalf() { return this.TopPart(0.5); }
    BottomHalf() { return this.BottomPart(0.5); }

    get w() { return this.width; }
    set w(v) { this.width = v; }
    get h() { return this.height; }
    set h(v) { this.height = v; }

    equals(other: { x: number; y: number; width: number; height: number } | null | undefined) {
        return other && this.x === other.x && this.y === other.y &&
            this.width === other.width && this.height === other.height;
    }

    toString() {
        return `(x:${this.x}, y:${this.y}, w:${this.width}, h:${this.height})`;
    }
}

globalThis.Vector2 = Vector2;
globalThis.Color = Color;
globalThis.Rect = Rect;

if (globalThis.__BP_VERBOSE__) jtask.log("[types] Vector2, Color, Rect loaded");
