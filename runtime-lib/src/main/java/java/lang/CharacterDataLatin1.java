package java.lang;

/*
 * （生成文件，勿手改；GenCharData 产出）java.lang 字符数据面（§31.7 C 档 java.*
 * → lib）。语义源：JDK Character 公开面全量导出（通用类别/大小写/数值/方向性）。
 * 表编码：区间表 hex 串 3 元组 (start,end,value) 升序不相交；映射表 2 元组
 * (src,dst) 升序（dst==src 省略）；bool 区间表 2 元组 (start,end)。
 */
final class CharacterDataLatin1 extends CharacterData {
    static final CharacterDataLatin1 instance = new CharacterDataLatin1();

    private static final int[] CAT = decode_0();

    private static final int[] DIGITB = decode_1();

    private static final int[] LOWERB = decode_2();

    private static final int[] UPPERB = decode_3();

    private static final int[] WHITEB = decode_4();

    private static final int[] MIRRORB = decode_5();

    private static final int[] JSTARTB = decode_6();

    private static final int[] JPARTB = decode_7();

    private static final int[] USTARTB = decode_8();

    private static final int[] UPARTB = decode_9();

    private static final int[] IGNB = decode_10();

    private static final int[] LOWERM = decode_11();

    private static final int[] UPPERM = decode_12();

    private static final int[] TITLEM = decode_13();

    private static final int[] DIGITM = decode_14();

    private static final int[] NUMM = decode_15();

    private static final int[] DIR = decode_16();

    private static final int[] MULTIU = decode_17();

    private static int rangeLookup(int[] t, int ch, int dflt) {
        int lo = 0, hi = t.length / 3 - 1;
        while (lo <= hi) {
            int mid = (lo + hi) >>> 1;
            int s = t[mid * 3], e = t[mid * 3 + 1];
            if (ch < s) hi = mid - 1;
            else if (ch > e) lo = mid + 1;
            else return t[mid * 3 + 2];
        }
        return dflt;
    }

    private static int mapLookup(int[] t, int ch) {
        int lo = 0, hi = t.length / 2 - 1;
        while (lo <= hi) {
            int mid = (lo + hi) >>> 1;
            int s = t[mid * 2];
            if (ch < s) hi = mid - 1;
            else if (ch > s) lo = mid + 1;
            else return t[mid * 2 + 1];
        }
        return -1;
    }

    private static boolean boolLookup(int[] t, int ch) {
        int lo = 0, hi = t.length / 2 - 1;
        while (lo <= hi) {
            int mid = (lo + hi) >>> 1;
            int s = t[mid * 2], e = t[mid * 2 + 1];
            if (ch < s) hi = mid - 1;
            else if (ch > e) lo = mid + 1;
            else return true;
        }
        return false;
    }

    private static void fill_0_0(int[] a, int o) {
        a[o + 0] = 0;
        a[o + 1] = 31;
        a[o + 2] = 15;
        a[o + 3] = 32;
        a[o + 4] = 32;
        a[o + 5] = 12;
        a[o + 6] = 33;
        a[o + 7] = 35;
        a[o + 8] = 24;
        a[o + 9] = 36;
        a[o + 10] = 36;
        a[o + 11] = 26;
        a[o + 12] = 37;
        a[o + 13] = 39;
        a[o + 14] = 24;
        a[o + 15] = 40;
        a[o + 16] = 40;
        a[o + 17] = 21;
        a[o + 18] = 41;
        a[o + 19] = 41;
        a[o + 20] = 22;
        a[o + 21] = 42;
        a[o + 22] = 42;
        a[o + 23] = 24;
        a[o + 24] = 43;
        a[o + 25] = 43;
        a[o + 26] = 25;
        a[o + 27] = 44;
        a[o + 28] = 44;
        a[o + 29] = 24;
        a[o + 30] = 45;
        a[o + 31] = 45;
        a[o + 32] = 20;
        a[o + 33] = 46;
        a[o + 34] = 47;
        a[o + 35] = 24;
        a[o + 36] = 48;
        a[o + 37] = 57;
        a[o + 38] = 9;
        a[o + 39] = 58;
        a[o + 40] = 59;
        a[o + 41] = 24;
        a[o + 42] = 60;
        a[o + 43] = 62;
        a[o + 44] = 25;
        a[o + 45] = 63;
        a[o + 46] = 64;
        a[o + 47] = 24;
        a[o + 48] = 65;
        a[o + 49] = 90;
        a[o + 50] = 1;
        a[o + 51] = 91;
        a[o + 52] = 91;
        a[o + 53] = 21;
        a[o + 54] = 92;
        a[o + 55] = 92;
        a[o + 56] = 24;
        a[o + 57] = 93;
        a[o + 58] = 93;
        a[o + 59] = 22;
        a[o + 60] = 94;
        a[o + 61] = 94;
        a[o + 62] = 27;
        a[o + 63] = 95;
        a[o + 64] = 95;
        a[o + 65] = 23;
        a[o + 66] = 96;
        a[o + 67] = 96;
        a[o + 68] = 27;
        a[o + 69] = 97;
        a[o + 70] = 122;
        a[o + 71] = 2;
        a[o + 72] = 123;
        a[o + 73] = 123;
        a[o + 74] = 21;
        a[o + 75] = 124;
        a[o + 76] = 124;
        a[o + 77] = 25;
        a[o + 78] = 125;
        a[o + 79] = 125;
        a[o + 80] = 22;
        a[o + 81] = 126;
        a[o + 82] = 126;
        a[o + 83] = 25;
        a[o + 84] = 127;
        a[o + 85] = 159;
        a[o + 86] = 15;
        a[o + 87] = 160;
        a[o + 88] = 160;
        a[o + 89] = 12;
        a[o + 90] = 161;
        a[o + 91] = 161;
        a[o + 92] = 24;
        a[o + 93] = 162;
        a[o + 94] = 165;
        a[o + 95] = 26;
        a[o + 96] = 166;
        a[o + 97] = 166;
        a[o + 98] = 28;
        a[o + 99] = 167;
        a[o + 100] = 167;
        a[o + 101] = 24;
        a[o + 102] = 168;
        a[o + 103] = 168;
        a[o + 104] = 27;
        a[o + 105] = 169;
        a[o + 106] = 169;
        a[o + 107] = 28;
        a[o + 108] = 170;
        a[o + 109] = 170;
        a[o + 110] = 5;
        a[o + 111] = 171;
        a[o + 112] = 171;
        a[o + 113] = 29;
        a[o + 114] = 172;
        a[o + 115] = 172;
        a[o + 116] = 25;
        a[o + 117] = 173;
        a[o + 118] = 173;
        a[o + 119] = 16;
        a[o + 120] = 174;
        a[o + 121] = 174;
        a[o + 122] = 28;
        a[o + 123] = 175;
        a[o + 124] = 175;
        a[o + 125] = 27;
        a[o + 126] = 176;
        a[o + 127] = 176;
        a[o + 128] = 28;
        a[o + 129] = 177;
        a[o + 130] = 177;
        a[o + 131] = 25;
        a[o + 132] = 178;
        a[o + 133] = 179;
        a[o + 134] = 11;
        a[o + 135] = 180;
        a[o + 136] = 180;
        a[o + 137] = 27;
        a[o + 138] = 181;
        a[o + 139] = 181;
        a[o + 140] = 2;
        a[o + 141] = 182;
        a[o + 142] = 183;
        a[o + 143] = 24;
        a[o + 144] = 184;
        a[o + 145] = 184;
        a[o + 146] = 27;
        a[o + 147] = 185;
        a[o + 148] = 185;
        a[o + 149] = 11;
        a[o + 150] = 186;
        a[o + 151] = 186;
        a[o + 152] = 5;
        a[o + 153] = 187;
        a[o + 154] = 187;
        a[o + 155] = 30;
        a[o + 156] = 188;
        a[o + 157] = 190;
        a[o + 158] = 11;
        a[o + 159] = 191;
        a[o + 160] = 191;
        a[o + 161] = 24;
        a[o + 162] = 192;
        a[o + 163] = 214;
        a[o + 164] = 1;
        a[o + 165] = 215;
        a[o + 166] = 215;
        a[o + 167] = 25;
        a[o + 168] = 216;
        a[o + 169] = 222;
        a[o + 170] = 1;
        a[o + 171] = 223;
        a[o + 172] = 246;
        a[o + 173] = 2;
        a[o + 174] = 247;
        a[o + 175] = 247;
        a[o + 176] = 25;
        a[o + 177] = 248;
        a[o + 178] = 255;
        a[o + 179] = 2;
    }
    private static int[] decode_0() {
        int[] a = new int[180];
        fill_0_0(a, 0);
        return a;
    }
    private static void fill_1_0(int[] a, int o) {
        a[o + 0] = 48;
        a[o + 1] = 57;
    }
    private static int[] decode_1() {
        int[] a = new int[2];
        fill_1_0(a, 0);
        return a;
    }
    private static void fill_2_0(int[] a, int o) {
        a[o + 0] = 97;
        a[o + 1] = 122;
        a[o + 2] = 170;
        a[o + 3] = 170;
        a[o + 4] = 181;
        a[o + 5] = 181;
        a[o + 6] = 186;
        a[o + 7] = 186;
        a[o + 8] = 223;
        a[o + 9] = 246;
        a[o + 10] = 248;
        a[o + 11] = 255;
    }
    private static int[] decode_2() {
        int[] a = new int[12];
        fill_2_0(a, 0);
        return a;
    }
    private static void fill_3_0(int[] a, int o) {
        a[o + 0] = 65;
        a[o + 1] = 90;
        a[o + 2] = 192;
        a[o + 3] = 214;
        a[o + 4] = 216;
        a[o + 5] = 222;
    }
    private static int[] decode_3() {
        int[] a = new int[6];
        fill_3_0(a, 0);
        return a;
    }
    private static void fill_4_0(int[] a, int o) {
        a[o + 0] = 9;
        a[o + 1] = 13;
        a[o + 2] = 28;
        a[o + 3] = 32;
    }
    private static int[] decode_4() {
        int[] a = new int[4];
        fill_4_0(a, 0);
        return a;
    }
    private static void fill_5_0(int[] a, int o) {
        a[o + 0] = 40;
        a[o + 1] = 41;
        a[o + 2] = 60;
        a[o + 3] = 60;
        a[o + 4] = 62;
        a[o + 5] = 62;
        a[o + 6] = 91;
        a[o + 7] = 91;
        a[o + 8] = 93;
        a[o + 9] = 93;
        a[o + 10] = 123;
        a[o + 11] = 123;
        a[o + 12] = 125;
        a[o + 13] = 125;
        a[o + 14] = 171;
        a[o + 15] = 171;
        a[o + 16] = 187;
        a[o + 17] = 187;
    }
    private static int[] decode_5() {
        int[] a = new int[18];
        fill_5_0(a, 0);
        return a;
    }
    private static void fill_6_0(int[] a, int o) {
        a[o + 0] = 36;
        a[o + 1] = 36;
        a[o + 2] = 65;
        a[o + 3] = 90;
        a[o + 4] = 95;
        a[o + 5] = 95;
        a[o + 6] = 97;
        a[o + 7] = 122;
        a[o + 8] = 162;
        a[o + 9] = 165;
        a[o + 10] = 170;
        a[o + 11] = 170;
        a[o + 12] = 181;
        a[o + 13] = 181;
        a[o + 14] = 186;
        a[o + 15] = 186;
        a[o + 16] = 192;
        a[o + 17] = 214;
        a[o + 18] = 216;
        a[o + 19] = 246;
        a[o + 20] = 248;
        a[o + 21] = 255;
    }
    private static int[] decode_6() {
        int[] a = new int[22];
        fill_6_0(a, 0);
        return a;
    }
    private static void fill_7_0(int[] a, int o) {
        a[o + 0] = 0;
        a[o + 1] = 8;
        a[o + 2] = 14;
        a[o + 3] = 27;
        a[o + 4] = 36;
        a[o + 5] = 36;
        a[o + 6] = 48;
        a[o + 7] = 57;
        a[o + 8] = 65;
        a[o + 9] = 90;
        a[o + 10] = 95;
        a[o + 11] = 95;
        a[o + 12] = 97;
        a[o + 13] = 122;
        a[o + 14] = 127;
        a[o + 15] = 159;
        a[o + 16] = 162;
        a[o + 17] = 165;
        a[o + 18] = 170;
        a[o + 19] = 170;
        a[o + 20] = 173;
        a[o + 21] = 173;
        a[o + 22] = 181;
        a[o + 23] = 181;
        a[o + 24] = 186;
        a[o + 25] = 186;
        a[o + 26] = 192;
        a[o + 27] = 214;
        a[o + 28] = 216;
        a[o + 29] = 246;
        a[o + 30] = 248;
        a[o + 31] = 255;
    }
    private static int[] decode_7() {
        int[] a = new int[32];
        fill_7_0(a, 0);
        return a;
    }
    private static void fill_8_0(int[] a, int o) {
        a[o + 0] = 65;
        a[o + 1] = 90;
        a[o + 2] = 97;
        a[o + 3] = 122;
        a[o + 4] = 170;
        a[o + 5] = 170;
        a[o + 6] = 181;
        a[o + 7] = 181;
        a[o + 8] = 186;
        a[o + 9] = 186;
        a[o + 10] = 192;
        a[o + 11] = 214;
        a[o + 12] = 216;
        a[o + 13] = 246;
        a[o + 14] = 248;
        a[o + 15] = 255;
    }
    private static int[] decode_8() {
        int[] a = new int[16];
        fill_8_0(a, 0);
        return a;
    }
    private static void fill_9_0(int[] a, int o) {
        a[o + 0] = 0;
        a[o + 1] = 8;
        a[o + 2] = 14;
        a[o + 3] = 27;
        a[o + 4] = 48;
        a[o + 5] = 57;
        a[o + 6] = 65;
        a[o + 7] = 90;
        a[o + 8] = 95;
        a[o + 9] = 95;
        a[o + 10] = 97;
        a[o + 11] = 122;
        a[o + 12] = 127;
        a[o + 13] = 159;
        a[o + 14] = 170;
        a[o + 15] = 170;
        a[o + 16] = 173;
        a[o + 17] = 173;
        a[o + 18] = 181;
        a[o + 19] = 181;
        a[o + 20] = 183;
        a[o + 21] = 183;
        a[o + 22] = 186;
        a[o + 23] = 186;
        a[o + 24] = 192;
        a[o + 25] = 214;
        a[o + 26] = 216;
        a[o + 27] = 246;
        a[o + 28] = 248;
        a[o + 29] = 255;
    }
    private static int[] decode_9() {
        int[] a = new int[30];
        fill_9_0(a, 0);
        return a;
    }
    private static void fill_10_0(int[] a, int o) {
        a[o + 0] = 0;
        a[o + 1] = 8;
        a[o + 2] = 14;
        a[o + 3] = 27;
        a[o + 4] = 127;
        a[o + 5] = 159;
        a[o + 6] = 173;
        a[o + 7] = 173;
    }
    private static int[] decode_10() {
        int[] a = new int[8];
        fill_10_0(a, 0);
        return a;
    }
    private static void fill_11_0(int[] a, int o) {
        a[o + 0] = 65;
        a[o + 1] = 97;
        a[o + 2] = 66;
        a[o + 3] = 98;
        a[o + 4] = 67;
        a[o + 5] = 99;
        a[o + 6] = 68;
        a[o + 7] = 100;
        a[o + 8] = 69;
        a[o + 9] = 101;
        a[o + 10] = 70;
        a[o + 11] = 102;
        a[o + 12] = 71;
        a[o + 13] = 103;
        a[o + 14] = 72;
        a[o + 15] = 104;
        a[o + 16] = 73;
        a[o + 17] = 105;
        a[o + 18] = 74;
        a[o + 19] = 106;
        a[o + 20] = 75;
        a[o + 21] = 107;
        a[o + 22] = 76;
        a[o + 23] = 108;
        a[o + 24] = 77;
        a[o + 25] = 109;
        a[o + 26] = 78;
        a[o + 27] = 110;
        a[o + 28] = 79;
        a[o + 29] = 111;
        a[o + 30] = 80;
        a[o + 31] = 112;
        a[o + 32] = 81;
        a[o + 33] = 113;
        a[o + 34] = 82;
        a[o + 35] = 114;
        a[o + 36] = 83;
        a[o + 37] = 115;
        a[o + 38] = 84;
        a[o + 39] = 116;
        a[o + 40] = 85;
        a[o + 41] = 117;
        a[o + 42] = 86;
        a[o + 43] = 118;
        a[o + 44] = 87;
        a[o + 45] = 119;
        a[o + 46] = 88;
        a[o + 47] = 120;
        a[o + 48] = 89;
        a[o + 49] = 121;
        a[o + 50] = 90;
        a[o + 51] = 122;
        a[o + 52] = 192;
        a[o + 53] = 224;
        a[o + 54] = 193;
        a[o + 55] = 225;
        a[o + 56] = 194;
        a[o + 57] = 226;
        a[o + 58] = 195;
        a[o + 59] = 227;
        a[o + 60] = 196;
        a[o + 61] = 228;
        a[o + 62] = 197;
        a[o + 63] = 229;
        a[o + 64] = 198;
        a[o + 65] = 230;
        a[o + 66] = 199;
        a[o + 67] = 231;
        a[o + 68] = 200;
        a[o + 69] = 232;
        a[o + 70] = 201;
        a[o + 71] = 233;
        a[o + 72] = 202;
        a[o + 73] = 234;
        a[o + 74] = 203;
        a[o + 75] = 235;
        a[o + 76] = 204;
        a[o + 77] = 236;
        a[o + 78] = 205;
        a[o + 79] = 237;
        a[o + 80] = 206;
        a[o + 81] = 238;
        a[o + 82] = 207;
        a[o + 83] = 239;
        a[o + 84] = 208;
        a[o + 85] = 240;
        a[o + 86] = 209;
        a[o + 87] = 241;
        a[o + 88] = 210;
        a[o + 89] = 242;
        a[o + 90] = 211;
        a[o + 91] = 243;
        a[o + 92] = 212;
        a[o + 93] = 244;
        a[o + 94] = 213;
        a[o + 95] = 245;
        a[o + 96] = 214;
        a[o + 97] = 246;
        a[o + 98] = 216;
        a[o + 99] = 248;
        a[o + 100] = 217;
        a[o + 101] = 249;
        a[o + 102] = 218;
        a[o + 103] = 250;
        a[o + 104] = 219;
        a[o + 105] = 251;
        a[o + 106] = 220;
        a[o + 107] = 252;
        a[o + 108] = 221;
        a[o + 109] = 253;
        a[o + 110] = 222;
        a[o + 111] = 254;
    }
    private static int[] decode_11() {
        int[] a = new int[112];
        fill_11_0(a, 0);
        return a;
    }
    private static void fill_12_0(int[] a, int o) {
        a[o + 0] = 97;
        a[o + 1] = 65;
        a[o + 2] = 98;
        a[o + 3] = 66;
        a[o + 4] = 99;
        a[o + 5] = 67;
        a[o + 6] = 100;
        a[o + 7] = 68;
        a[o + 8] = 101;
        a[o + 9] = 69;
        a[o + 10] = 102;
        a[o + 11] = 70;
        a[o + 12] = 103;
        a[o + 13] = 71;
        a[o + 14] = 104;
        a[o + 15] = 72;
        a[o + 16] = 105;
        a[o + 17] = 73;
        a[o + 18] = 106;
        a[o + 19] = 74;
        a[o + 20] = 107;
        a[o + 21] = 75;
        a[o + 22] = 108;
        a[o + 23] = 76;
        a[o + 24] = 109;
        a[o + 25] = 77;
        a[o + 26] = 110;
        a[o + 27] = 78;
        a[o + 28] = 111;
        a[o + 29] = 79;
        a[o + 30] = 112;
        a[o + 31] = 80;
        a[o + 32] = 113;
        a[o + 33] = 81;
        a[o + 34] = 114;
        a[o + 35] = 82;
        a[o + 36] = 115;
        a[o + 37] = 83;
        a[o + 38] = 116;
        a[o + 39] = 84;
        a[o + 40] = 117;
        a[o + 41] = 85;
        a[o + 42] = 118;
        a[o + 43] = 86;
        a[o + 44] = 119;
        a[o + 45] = 87;
        a[o + 46] = 120;
        a[o + 47] = 88;
        a[o + 48] = 121;
        a[o + 49] = 89;
        a[o + 50] = 122;
        a[o + 51] = 90;
        a[o + 52] = 181;
        a[o + 53] = 924;
        a[o + 54] = 224;
        a[o + 55] = 192;
        a[o + 56] = 225;
        a[o + 57] = 193;
        a[o + 58] = 226;
        a[o + 59] = 194;
        a[o + 60] = 227;
        a[o + 61] = 195;
        a[o + 62] = 228;
        a[o + 63] = 196;
        a[o + 64] = 229;
        a[o + 65] = 197;
        a[o + 66] = 230;
        a[o + 67] = 198;
        a[o + 68] = 231;
        a[o + 69] = 199;
        a[o + 70] = 232;
        a[o + 71] = 200;
        a[o + 72] = 233;
        a[o + 73] = 201;
        a[o + 74] = 234;
        a[o + 75] = 202;
        a[o + 76] = 235;
        a[o + 77] = 203;
        a[o + 78] = 236;
        a[o + 79] = 204;
        a[o + 80] = 237;
        a[o + 81] = 205;
        a[o + 82] = 238;
        a[o + 83] = 206;
        a[o + 84] = 239;
        a[o + 85] = 207;
        a[o + 86] = 240;
        a[o + 87] = 208;
        a[o + 88] = 241;
        a[o + 89] = 209;
        a[o + 90] = 242;
        a[o + 91] = 210;
        a[o + 92] = 243;
        a[o + 93] = 211;
        a[o + 94] = 244;
        a[o + 95] = 212;
        a[o + 96] = 245;
        a[o + 97] = 213;
        a[o + 98] = 246;
        a[o + 99] = 214;
        a[o + 100] = 248;
        a[o + 101] = 216;
        a[o + 102] = 249;
        a[o + 103] = 217;
        a[o + 104] = 250;
        a[o + 105] = 218;
        a[o + 106] = 251;
        a[o + 107] = 219;
        a[o + 108] = 252;
        a[o + 109] = 220;
        a[o + 110] = 253;
        a[o + 111] = 221;
        a[o + 112] = 254;
        a[o + 113] = 222;
        a[o + 114] = 255;
        a[o + 115] = 376;
    }
    private static int[] decode_12() {
        int[] a = new int[116];
        fill_12_0(a, 0);
        return a;
    }
    private static void fill_13_0(int[] a, int o) {
        a[o + 0] = 97;
        a[o + 1] = 65;
        a[o + 2] = 98;
        a[o + 3] = 66;
        a[o + 4] = 99;
        a[o + 5] = 67;
        a[o + 6] = 100;
        a[o + 7] = 68;
        a[o + 8] = 101;
        a[o + 9] = 69;
        a[o + 10] = 102;
        a[o + 11] = 70;
        a[o + 12] = 103;
        a[o + 13] = 71;
        a[o + 14] = 104;
        a[o + 15] = 72;
        a[o + 16] = 105;
        a[o + 17] = 73;
        a[o + 18] = 106;
        a[o + 19] = 74;
        a[o + 20] = 107;
        a[o + 21] = 75;
        a[o + 22] = 108;
        a[o + 23] = 76;
        a[o + 24] = 109;
        a[o + 25] = 77;
        a[o + 26] = 110;
        a[o + 27] = 78;
        a[o + 28] = 111;
        a[o + 29] = 79;
        a[o + 30] = 112;
        a[o + 31] = 80;
        a[o + 32] = 113;
        a[o + 33] = 81;
        a[o + 34] = 114;
        a[o + 35] = 82;
        a[o + 36] = 115;
        a[o + 37] = 83;
        a[o + 38] = 116;
        a[o + 39] = 84;
        a[o + 40] = 117;
        a[o + 41] = 85;
        a[o + 42] = 118;
        a[o + 43] = 86;
        a[o + 44] = 119;
        a[o + 45] = 87;
        a[o + 46] = 120;
        a[o + 47] = 88;
        a[o + 48] = 121;
        a[o + 49] = 89;
        a[o + 50] = 122;
        a[o + 51] = 90;
        a[o + 52] = 181;
        a[o + 53] = 924;
        a[o + 54] = 224;
        a[o + 55] = 192;
        a[o + 56] = 225;
        a[o + 57] = 193;
        a[o + 58] = 226;
        a[o + 59] = 194;
        a[o + 60] = 227;
        a[o + 61] = 195;
        a[o + 62] = 228;
        a[o + 63] = 196;
        a[o + 64] = 229;
        a[o + 65] = 197;
        a[o + 66] = 230;
        a[o + 67] = 198;
        a[o + 68] = 231;
        a[o + 69] = 199;
        a[o + 70] = 232;
        a[o + 71] = 200;
        a[o + 72] = 233;
        a[o + 73] = 201;
        a[o + 74] = 234;
        a[o + 75] = 202;
        a[o + 76] = 235;
        a[o + 77] = 203;
        a[o + 78] = 236;
        a[o + 79] = 204;
        a[o + 80] = 237;
        a[o + 81] = 205;
        a[o + 82] = 238;
        a[o + 83] = 206;
        a[o + 84] = 239;
        a[o + 85] = 207;
        a[o + 86] = 240;
        a[o + 87] = 208;
        a[o + 88] = 241;
        a[o + 89] = 209;
        a[o + 90] = 242;
        a[o + 91] = 210;
        a[o + 92] = 243;
        a[o + 93] = 211;
        a[o + 94] = 244;
        a[o + 95] = 212;
        a[o + 96] = 245;
        a[o + 97] = 213;
        a[o + 98] = 246;
        a[o + 99] = 214;
        a[o + 100] = 248;
        a[o + 101] = 216;
        a[o + 102] = 249;
        a[o + 103] = 217;
        a[o + 104] = 250;
        a[o + 105] = 218;
        a[o + 106] = 251;
        a[o + 107] = 219;
        a[o + 108] = 252;
        a[o + 109] = 220;
        a[o + 110] = 253;
        a[o + 111] = 221;
        a[o + 112] = 254;
        a[o + 113] = 222;
        a[o + 114] = 255;
        a[o + 115] = 376;
    }
    private static int[] decode_13() {
        int[] a = new int[116];
        fill_13_0(a, 0);
        return a;
    }
    private static void fill_14_0(int[] a, int o) {
        a[o + 0] = 48;
        a[o + 1] = 0;
        a[o + 2] = 49;
        a[o + 3] = 1;
        a[o + 4] = 50;
        a[o + 5] = 2;
        a[o + 6] = 51;
        a[o + 7] = 3;
        a[o + 8] = 52;
        a[o + 9] = 4;
        a[o + 10] = 53;
        a[o + 11] = 5;
        a[o + 12] = 54;
        a[o + 13] = 6;
        a[o + 14] = 55;
        a[o + 15] = 7;
        a[o + 16] = 56;
        a[o + 17] = 8;
        a[o + 18] = 57;
        a[o + 19] = 9;
        a[o + 20] = 65;
        a[o + 21] = 10;
        a[o + 22] = 66;
        a[o + 23] = 11;
        a[o + 24] = 67;
        a[o + 25] = 12;
        a[o + 26] = 68;
        a[o + 27] = 13;
        a[o + 28] = 69;
        a[o + 29] = 14;
        a[o + 30] = 70;
        a[o + 31] = 15;
        a[o + 32] = 71;
        a[o + 33] = 16;
        a[o + 34] = 72;
        a[o + 35] = 17;
        a[o + 36] = 73;
        a[o + 37] = 18;
        a[o + 38] = 74;
        a[o + 39] = 19;
        a[o + 40] = 75;
        a[o + 41] = 20;
        a[o + 42] = 76;
        a[o + 43] = 21;
        a[o + 44] = 77;
        a[o + 45] = 22;
        a[o + 46] = 78;
        a[o + 47] = 23;
        a[o + 48] = 79;
        a[o + 49] = 24;
        a[o + 50] = 80;
        a[o + 51] = 25;
        a[o + 52] = 81;
        a[o + 53] = 26;
        a[o + 54] = 82;
        a[o + 55] = 27;
        a[o + 56] = 83;
        a[o + 57] = 28;
        a[o + 58] = 84;
        a[o + 59] = 29;
        a[o + 60] = 85;
        a[o + 61] = 30;
        a[o + 62] = 86;
        a[o + 63] = 31;
        a[o + 64] = 87;
        a[o + 65] = 32;
        a[o + 66] = 88;
        a[o + 67] = 33;
        a[o + 68] = 89;
        a[o + 69] = 34;
        a[o + 70] = 90;
        a[o + 71] = 35;
        a[o + 72] = 97;
        a[o + 73] = 10;
        a[o + 74] = 98;
        a[o + 75] = 11;
        a[o + 76] = 99;
        a[o + 77] = 12;
        a[o + 78] = 100;
        a[o + 79] = 13;
        a[o + 80] = 101;
        a[o + 81] = 14;
        a[o + 82] = 102;
        a[o + 83] = 15;
        a[o + 84] = 103;
        a[o + 85] = 16;
        a[o + 86] = 104;
        a[o + 87] = 17;
        a[o + 88] = 105;
        a[o + 89] = 18;
        a[o + 90] = 106;
        a[o + 91] = 19;
        a[o + 92] = 107;
        a[o + 93] = 20;
        a[o + 94] = 108;
        a[o + 95] = 21;
        a[o + 96] = 109;
        a[o + 97] = 22;
        a[o + 98] = 110;
        a[o + 99] = 23;
        a[o + 100] = 111;
        a[o + 101] = 24;
        a[o + 102] = 112;
        a[o + 103] = 25;
        a[o + 104] = 113;
        a[o + 105] = 26;
        a[o + 106] = 114;
        a[o + 107] = 27;
        a[o + 108] = 115;
        a[o + 109] = 28;
        a[o + 110] = 116;
        a[o + 111] = 29;
        a[o + 112] = 117;
        a[o + 113] = 30;
        a[o + 114] = 118;
        a[o + 115] = 31;
        a[o + 116] = 119;
        a[o + 117] = 32;
        a[o + 118] = 120;
        a[o + 119] = 33;
        a[o + 120] = 121;
        a[o + 121] = 34;
        a[o + 122] = 122;
        a[o + 123] = 35;
    }
    private static int[] decode_14() {
        int[] a = new int[124];
        fill_14_0(a, 0);
        return a;
    }
    private static void fill_15_0(int[] a, int o) {
        a[o + 0] = 48;
        a[o + 1] = 0;
        a[o + 2] = 49;
        a[o + 3] = 1;
        a[o + 4] = 50;
        a[o + 5] = 2;
        a[o + 6] = 51;
        a[o + 7] = 3;
        a[o + 8] = 52;
        a[o + 9] = 4;
        a[o + 10] = 53;
        a[o + 11] = 5;
        a[o + 12] = 54;
        a[o + 13] = 6;
        a[o + 14] = 55;
        a[o + 15] = 7;
        a[o + 16] = 56;
        a[o + 17] = 8;
        a[o + 18] = 57;
        a[o + 19] = 9;
        a[o + 20] = 65;
        a[o + 21] = 10;
        a[o + 22] = 66;
        a[o + 23] = 11;
        a[o + 24] = 67;
        a[o + 25] = 12;
        a[o + 26] = 68;
        a[o + 27] = 13;
        a[o + 28] = 69;
        a[o + 29] = 14;
        a[o + 30] = 70;
        a[o + 31] = 15;
        a[o + 32] = 71;
        a[o + 33] = 16;
        a[o + 34] = 72;
        a[o + 35] = 17;
        a[o + 36] = 73;
        a[o + 37] = 18;
        a[o + 38] = 74;
        a[o + 39] = 19;
        a[o + 40] = 75;
        a[o + 41] = 20;
        a[o + 42] = 76;
        a[o + 43] = 21;
        a[o + 44] = 77;
        a[o + 45] = 22;
        a[o + 46] = 78;
        a[o + 47] = 23;
        a[o + 48] = 79;
        a[o + 49] = 24;
        a[o + 50] = 80;
        a[o + 51] = 25;
        a[o + 52] = 81;
        a[o + 53] = 26;
        a[o + 54] = 82;
        a[o + 55] = 27;
        a[o + 56] = 83;
        a[o + 57] = 28;
        a[o + 58] = 84;
        a[o + 59] = 29;
        a[o + 60] = 85;
        a[o + 61] = 30;
        a[o + 62] = 86;
        a[o + 63] = 31;
        a[o + 64] = 87;
        a[o + 65] = 32;
        a[o + 66] = 88;
        a[o + 67] = 33;
        a[o + 68] = 89;
        a[o + 69] = 34;
        a[o + 70] = 90;
        a[o + 71] = 35;
        a[o + 72] = 97;
        a[o + 73] = 10;
        a[o + 74] = 98;
        a[o + 75] = 11;
        a[o + 76] = 99;
        a[o + 77] = 12;
        a[o + 78] = 100;
        a[o + 79] = 13;
        a[o + 80] = 101;
        a[o + 81] = 14;
        a[o + 82] = 102;
        a[o + 83] = 15;
        a[o + 84] = 103;
        a[o + 85] = 16;
        a[o + 86] = 104;
        a[o + 87] = 17;
        a[o + 88] = 105;
        a[o + 89] = 18;
        a[o + 90] = 106;
        a[o + 91] = 19;
        a[o + 92] = 107;
        a[o + 93] = 20;
        a[o + 94] = 108;
        a[o + 95] = 21;
        a[o + 96] = 109;
        a[o + 97] = 22;
        a[o + 98] = 110;
        a[o + 99] = 23;
        a[o + 100] = 111;
        a[o + 101] = 24;
        a[o + 102] = 112;
        a[o + 103] = 25;
        a[o + 104] = 113;
        a[o + 105] = 26;
        a[o + 106] = 114;
        a[o + 107] = 27;
        a[o + 108] = 115;
        a[o + 109] = 28;
        a[o + 110] = 116;
        a[o + 111] = 29;
        a[o + 112] = 117;
        a[o + 113] = 30;
        a[o + 114] = 118;
        a[o + 115] = 31;
        a[o + 116] = 119;
        a[o + 117] = 32;
        a[o + 118] = 120;
        a[o + 119] = 33;
        a[o + 120] = 121;
        a[o + 121] = 34;
        a[o + 122] = 122;
        a[o + 123] = 35;
        a[o + 124] = 178;
        a[o + 125] = 2;
        a[o + 126] = 179;
        a[o + 127] = 3;
        a[o + 128] = 185;
        a[o + 129] = 1;
        a[o + 130] = 188;
        a[o + 131] = 16777215;
        a[o + 132] = 16646144;
        a[o + 133] = 12451839;
        a[o + 134] = 16776704;
        a[o + 135] = 48895;
        a[o + 136] = 16777214;
    }
    private static int[] decode_15() {
        int[] a = new int[137];
        fill_15_0(a, 0);
        return a;
    }
    private static void fill_16_0(int[] a, int o) {
        a[o + 0] = 0;
        a[o + 1] = 8;
        a[o + 2] = 9;
        a[o + 3] = 9;
        a[o + 4] = 9;
        a[o + 5] = 11;
        a[o + 6] = 10;
        a[o + 7] = 10;
        a[o + 8] = 10;
        a[o + 9] = 11;
        a[o + 10] = 11;
        a[o + 11] = 11;
        a[o + 12] = 12;
        a[o + 13] = 12;
        a[o + 14] = 12;
        a[o + 15] = 13;
        a[o + 16] = 13;
        a[o + 17] = 10;
        a[o + 18] = 14;
        a[o + 19] = 27;
        a[o + 20] = 9;
        a[o + 21] = 28;
        a[o + 22] = 30;
        a[o + 23] = 10;
        a[o + 24] = 31;
        a[o + 25] = 31;
        a[o + 26] = 11;
        a[o + 27] = 32;
        a[o + 28] = 32;
        a[o + 29] = 12;
        a[o + 30] = 33;
        a[o + 31] = 34;
        a[o + 32] = 13;
        a[o + 33] = 35;
        a[o + 34] = 37;
        a[o + 35] = 5;
        a[o + 36] = 38;
        a[o + 37] = 42;
        a[o + 38] = 13;
        a[o + 39] = 43;
        a[o + 40] = 43;
        a[o + 41] = 4;
        a[o + 42] = 44;
        a[o + 43] = 44;
        a[o + 44] = 7;
        a[o + 45] = 45;
        a[o + 46] = 45;
        a[o + 47] = 4;
        a[o + 48] = 46;
        a[o + 49] = 47;
        a[o + 50] = 7;
        a[o + 51] = 48;
        a[o + 52] = 57;
        a[o + 53] = 3;
        a[o + 54] = 58;
        a[o + 55] = 58;
        a[o + 56] = 7;
        a[o + 57] = 59;
        a[o + 58] = 64;
        a[o + 59] = 13;
        a[o + 60] = 65;
        a[o + 61] = 90;
        a[o + 62] = 0;
        a[o + 63] = 91;
        a[o + 64] = 96;
        a[o + 65] = 13;
        a[o + 66] = 97;
        a[o + 67] = 122;
        a[o + 68] = 0;
        a[o + 69] = 123;
        a[o + 70] = 126;
        a[o + 71] = 13;
        a[o + 72] = 127;
        a[o + 73] = 132;
        a[o + 74] = 9;
        a[o + 75] = 133;
        a[o + 76] = 133;
        a[o + 77] = 10;
        a[o + 78] = 134;
        a[o + 79] = 159;
        a[o + 80] = 9;
        a[o + 81] = 160;
        a[o + 82] = 160;
        a[o + 83] = 7;
        a[o + 84] = 161;
        a[o + 85] = 161;
        a[o + 86] = 13;
        a[o + 87] = 162;
        a[o + 88] = 165;
        a[o + 89] = 5;
        a[o + 90] = 166;
        a[o + 91] = 169;
        a[o + 92] = 13;
        a[o + 93] = 170;
        a[o + 94] = 170;
        a[o + 95] = 0;
        a[o + 96] = 171;
        a[o + 97] = 172;
        a[o + 98] = 13;
        a[o + 99] = 173;
        a[o + 100] = 173;
        a[o + 101] = 9;
        a[o + 102] = 174;
        a[o + 103] = 175;
        a[o + 104] = 13;
        a[o + 105] = 176;
        a[o + 106] = 177;
        a[o + 107] = 5;
        a[o + 108] = 178;
        a[o + 109] = 179;
        a[o + 110] = 3;
        a[o + 111] = 180;
        a[o + 112] = 180;
        a[o + 113] = 13;
        a[o + 114] = 181;
        a[o + 115] = 181;
        a[o + 116] = 0;
        a[o + 117] = 182;
        a[o + 118] = 184;
        a[o + 119] = 13;
        a[o + 120] = 185;
        a[o + 121] = 185;
        a[o + 122] = 3;
        a[o + 123] = 186;
        a[o + 124] = 186;
        a[o + 125] = 0;
        a[o + 126] = 187;
        a[o + 127] = 191;
        a[o + 128] = 13;
        a[o + 129] = 192;
        a[o + 130] = 214;
        a[o + 131] = 0;
        a[o + 132] = 215;
        a[o + 133] = 215;
        a[o + 134] = 13;
        a[o + 135] = 216;
        a[o + 136] = 246;
        a[o + 137] = 0;
        a[o + 138] = 247;
        a[o + 139] = 247;
        a[o + 140] = 13;
        a[o + 141] = 248;
        a[o + 142] = 255;
        a[o + 143] = 0;
    }
    private static int[] decode_16() {
        int[] a = new int[144];
        fill_16_0(a, 0);
        return a;
    }
    private static void fill_17_0(int[] a, int o) {
        a[o + 0] = 223;
        a[o + 1] = 2;
        a[o + 2] = 83;
        a[o + 3] = 83;
        a[o + 4] = 0;
    }
    private static int[] decode_17() {
        int[] a = new int[5];
        fill_17_0(a, 0);
        return a;
    }

    private static int[] parse(String... chunks) {
        int n = 0;
        for (int i = 0; i < chunks.length; i++) n += chunks[i].length() / 6;
        int[] t = new int[n];
        int k = 0;
        for (int ci = 0; ci < chunks.length; ci++) {
            String c = chunks[ci];
            for (int i = 0; i + 6 <= c.length(); i += 6) {
                int v = 0;
                for (int j = i; j < i + 6; j++) {
                    char ch = c.charAt(j);
                    v = (v << 4) | (ch <= '9' ? ch - '0' : (ch | 0x20) - 'a' + 10);
                }
                t[k++] = v;
            }
        }
        return t;
    }


    @Override
    int getProperties(int ch) {
        // 零消费方（CharacterData 内部面；VM 内无 getProperties 调用点）——占位 0。
        return 0;
    }

    @Override
    int getType(int ch) {
        return rangeLookup(CAT, ch, Character.UNASSIGNED);
    }

    @Override
    boolean isDigit(int ch) {
        return boolLookup(DIGITB, ch);
    }

    @Override
    boolean isLowerCase(int ch) {
        return boolLookup(LOWERB, ch);
    }

    @Override
    boolean isUpperCase(int ch) {
        return boolLookup(UPPERB, ch);
    }

    @Override
    boolean isWhitespace(int ch) {
        return boolLookup(WHITEB, ch);
    }

    @Override
    boolean isMirrored(int ch) {
        return boolLookup(MIRRORB, ch);
    }

    @Override
    boolean isJavaIdentifierStart(int ch) {
        return boolLookup(JSTARTB, ch);
    }

    @Override
    boolean isJavaIdentifierPart(int ch) {
        return boolLookup(JPARTB, ch);
    }

    @Override
    boolean isUnicodeIdentifierStart(int ch) {
        return boolLookup(USTARTB, ch);
    }

    @Override
    boolean isUnicodeIdentifierPart(int ch) {
        return boolLookup(UPARTB, ch);
    }

    @Override
    boolean isIdentifierIgnorable(int ch) {
        return boolLookup(IGNB, ch);
    }

    @Override
    int toLowerCase(int ch) {
        // ASCII 快路径：A-Z 以外全部恒等，避免每次调用都走表查找。
        if (ch < 128) return (ch >= 'A' && ch <= 'Z') ? (ch + 32) : ch;
        int v = mapLookup(LOWERM, ch);
        return v == -1 ? ch : v;
    }

    @Override
    int toUpperCase(int ch) {
        if (ch < 128) return (ch >= 'a' && ch <= 'z') ? (ch - 32) : ch;
        int v = mapLookup(UPPERM, ch);
        return v == -1 ? ch : v;
    }

    @Override
    int toTitleCase(int ch) {
        int v = mapLookup(TITLEM, ch);
        return v == -1 ? ch : v;
    }

    @Override
    int toUpperCaseEx(int ch) {
        int i = multiIndex(ch);
        return i < 0 ? toUpperCase(ch) : -1;
    }

    @Override
    char[] toUpperCaseCharArray(int ch) {
        int i = multiIndex(ch);
        if (i < 0) return null;
        int n = MULTIU[i + 1];
        char[] out = new char[n];
        for (int j = 0; j < n; j++) out[j] = (char) MULTIU[i + 2 + j];
        return out;
    }

    private static int multiIndex(int ch) {
        int lo = 0, hi = MULTIU.length / 5 - 1;
        while (lo <= hi) {
            int mid = (lo + hi) >>> 1;
            int s = MULTIU[mid * 5];
            if (ch < s) hi = mid - 1;
            else if (ch > s) lo = mid + 1;
            else return mid * 5;
        }
        return -1;
    }

    @Override
    int digit(int ch, int radix) {
        int v = mapLookup(DIGITM, ch);
        return (v >= 0 && v < radix) ? v : -1;
    }

    @Override
    int getNumericValue(int ch) {
        return mapLookup(NUMM, ch);
    }

    @Override
    byte getDirectionality(int ch) {
        return (byte) rangeLookup(DIR, ch, -1);
    }
}
