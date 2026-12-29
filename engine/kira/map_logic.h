typedef struct { s32 map; float ox, oy; } RoomRec;
typedef struct { u32 code; s16 rect[4]; } MarkRec;
typedef struct { u16 first, count; MarkRec* recs; } MarkTable;
typedef struct { char tex[16], mark[16]; s8 nav[4]; u8 ntab; MarkTable tab[2]; } MapRec;
typedef struct { s16 flag, kind, title, text; char pic[2][24]; } MemoRec;
static RoomRec* s_rooms;
static int s_nrooms;
static MapRec s_maps[N_MAPS];
static bool available(int m)
{
	switch (m) {
	case 0: return false;
	case 1: case 2: case 3: return F(24);
	case 4: case 5: case 6: return F(25);
	case 7: case 8: return F(26);
	case 9: case 10: case 11: return F(26) && F(25);
	case 12: case 13: return F(27);
	case 14: case 15: return F(215) && F(27);
	case 16: case 17: return F(28);
	case 18: case 19: return F(29);
	case 20: case 21: case 22: case 23: return F(30) || F(31);
	case 24: case 25: case 26: case 27: return F(476) && (F(30) || F(31));
	case 28: case 29: case 30: case 31: return F(31);
	case 32: case 33: case 34: case 35: return F(476) && F(31);
	case 36: return F(670);
	default: return true;
	}
}
static int james_map(int room, float x, float y, float z)
{
	int m = room >= 0 && room < s_nrooms ? s_rooms[room].map : 0;
	switch (room) {
	case 0x08:      // town west: the east map's corner
		m = x >= 40298.0f && x < 79561.0f && z >= -60828.848f && z < -59016.0f ? 2 : 3;
		break;
	case 0x0e:      // the lake: the town map once James is across
		m = F(381) ? 1 : !F(379) ? 3 : 1;
		break;
	case 0x0f:      // apartment stairs: the floor from the height (y down)
		if (y > -750.0f || (x < -60000.0f && y > -1000.0f)) m = 4;
		else if (y <= -2350.0f && (x >= -60000.0f || y <= -2600.0f)) m = 6;
		else m = 5;
		break;
	case 0x10:
		if (y > -900.0f || (z > -19300.0f && y > -1150.0f)) m = 4;
		else if (y <= -2700.0f && (z <= -19300.0f || y <= -3450.0f)) m = 6;
		else m = 5;
		break;
	case 0x11:
		if (y > -900.0f || (z > -59300.0f && y > -1150.0f)) m = 4;
		else if (y <= -2700.0f && (z <= -59300.0f || y <= -3450.0f)) m = 6;
		else m = 5;
		break;
	case 0x20: m = z < -19200.0f && y > -1050.0f ? 7 : 8; break;
	case 0x21: m = y >= -855.0f && (z <= -99431.0f || y >= -854.0f) ? 7 : 8; break;
	case 0x29: m = y <= -950.0f && (z <= -100000.0f || y <= -1200.0f) ? 13 : 12; break;
	case 0x2a:
		if (F(17)) m = 12;
		if (F(18) || F(19)) m = 13;
		break;
	case 0x46:
		if (F(17)) m = 14;
		if (F(18) || F(19)) m = 15;
		break;
	case 0x47: m = y >= -1000.0f || (z > -219978.0f && y > -1001.0f) ? 14 : 15; break;
	case 0x48:
		if (y < 645.0f)
			m = y <= -1000.0f ? 15 : 12;
		break;
	case 0x91: case 0xab: {
		bool up = y < -920.0f || (z < -20020.0f && y < -874.0f);
		m = room == 0x91 ? (up ? 0x1d : 0x1c) : (up ? 0x21 : 0x20);
		break;
	}
	case 0x92: m = y <= -1400.0f ? 0x16 : 0x15; break;
	case 0xb8: m = F(479) ? 0x18 : 0x1a; break;
	}
	if (F(25) && F(26)) {               // both apartment maps: the combined ones
		if (m >= 4 && m <= 6) m += 5;
		else if (m >= 7 && m <= 8) m += 2;
	}
	if (F(31) && m >= 20 && m < 28)     // the employee map adds the staff rooms
		m += 8;
	return m == 0x11 ? 0x10 : m;
}
static bool james_pos(float* X, float* Y)
{
	int r = s_room;
	float x = s_pl.x, y = s_pl.y, z = s_pl.z;
	float ox = r >= 0 && r < s_nrooms ? s_rooms[r].ox : 0.0f, oy = r >= 0 && r < s_nrooms ? s_rooms[r].oy : 0.0f;
	float kx = 0.01477f, kz = 0.019658f;      // _DAT_006aef8c / 006aef88, most rooms
	switch (r) {
	case 1: case 2: case 5: case 6: case 9: case 10: case 11: case 12: case 13: case 0x5c: case 0xbe: case 0xd5:
		*X = ox, *Y = oy;
		return true;
	case 3: kx = 0.00053f, kz = 0.00079f; break;
	case 4: kx = 0.00142f, kz = 0.00196f; break;
	case 7: case 0x12: case 0x15: case 0x1f: case 0x25: case 0x26: kx = 0.00801f, kz = 0.01037f; break;
	case 8:
		if (x > 30453.578f && x < 35961.0f && z >= -60828.848f && z < -59016.0f) {
			*X = 212.4619f, *Y = 183.76071f;
			return true;
		}
		if (x >= 40298.0f && x < 79561.0f && z >= -60828.848f && z < -59016.0f) {
			*X = x * 0.00071f - 217.0f, *Y = 67.0f - z * 0.00196f;
			return true;
		}
		kx = 0.00146f, kz = 0.00196f;
		break;
	case 0x0e:
		if (F(381)) { *X = -87.21007f, *Y = -134.06479f; return true; }
		if (!F(379)) { *X = -78.40884f, *Y = -178.77686f; return true; }
		return false;                       // on the boat
	case 0x29: {
		const float K = 0.013396f, KZ = 0.019375f;
		if (y > -950.0f || (z > -100000.0f && y > -1200.0f)) *X = x * K + 879.8f, *Y = -1988.8f - z * KZ;
		else if (y <= -2950.0f && (z <= -100000.0f || y <= -3200.0f)) {
			if (y <= -4950.0f && (z <= -100000.0f || y <= -5200.0f)) *X = x * K + 631.7003f, *Y = -1956.7996f - z * KZ;
			else *X = x * K + 916.4001f, *Y = -2086.5996f - z * KZ;
		} else *X = x * K + 916.2002f, *Y = -1847.7001f - z * KZ;
		return true;
	}
	case 0x2a: case 0x46: {
		static const float off[2][3][2] = {
			{ { 1421.101f, 531.0004f }, { 1421.101f, 289.9001f }, { 1385.2999f, 426.99988f } },
			{ { 240.9f, 6029.8965f }, { 238.69986f, 5789.196f }, { 203.69986f, 5931.196f } },
		};
		int i = F(19) ? 0 : F(18) ? 1 : F(17) ? 2 : -1;
		if (i < 0)
			return false;
		*X = x * 0.01477f + off[r == 0x46][i][0], *Y = z * -0.019658f - off[r == 0x46][i][1];
		return true;
	}
	case 0x3b: kx = 0.014716f, kz = 0.019583f; break;
	case 0x47: {
		const float K = 0.013396f, KZ = 0.019375f;
		float bx = 915.0f, by = -313.9f;
		if (y >= 1001.0f || (y >= 1000.0f && z > -220067.0f)) bx = 878.0f, by = -31.9f;
		else if (y >= -1000.0f || (z > -219978.0f && y > -1001.0f)) bx = 878.80005f, by = -211.9f;
		else if (y >= -2998.0f || (z > -220003.0f && y > -3000.0f)) bx = 915.0f, by = -73.9f;
		else if (y <= -5000.0f && (z <= -220011.0f || y < -5000.0f)) bx = 630.0f, by = -183.9f;
		*X = x * K + bx, *Y = by - z * KZ - 4096.0f;
		return true;
	}
	case 0x48:
		if (y >= 1700.0f) { *X = 0.0f, *Y = -1000.0f; return true; }
		if (y <= -1000.0f) {
			*X = x * 0.013396f + 1303.0f;
			*Y = (y <= -3000.0f ? 366.19952f : 607.19952f) - z * 0.016455f - 4096.0f;
		} else {
			*X = x * 0.013396f + 1267.3004f, *Y = z * -0.019375f - 177.0f - 4096.0f;
		}
		return true;
	case 0x66: case 0x67: case 0x68: case 0x69: case 0x6a: case 0x6b: case 0x6c: case 0x6d: case 0x6e:
	case 0x6f: case 0x70: case 0x71: case 0x72: case 0x73: case 0x74: {
		// prison maps drawn turned a quarter: the axes swap
		float a = x * 0.01377f + ox, b = oy - z * (r == 0x72 ? 0.009988f : 0.010408f);
		*X = b, *Y = -a;
		return true;
	}
	default:
		if (r >= 0x78 && r <= 0x8d) {
			float a = x * 0.01007f + ox, b = oy - z * 0.0089f;
			*X = -b, *Y = a;
			return true;
		}
		if ((r >= 0x0f && r <= 0x1e) || (r >= 0x20 && r <= 0x24) || r == 0x27 || r == 0x28)
			kx = 0.0087f, kz = 0.0096f;
		else if (r == 0x91 || (r >= 0x93 && r <= 0x98) || (r >= 0x9b && r <= 0x9e) || (r >= 0xa5 && r <= 0xa7) ||
		         r == 0xab || r == 0xb0 || r == 0xb6 || r == 0xb7)
			kx = 0.0164f, kz = 0.01875f;
		else if (r == 0x92 || r == 0xa2 || r == 0xac)
			kx = 0.0164f, kz = 0.0209f;
		else if (r == 0x99)
			kx = 0.01597f, kz = 0.0207f;
		else if (r == 0x9a || r == 0x9f || r == 0xa0 || r == 0xa1 || r == 0xa3 || r == 0xa8 || r == 0xa9 ||
		         (r >= 0xad && r <= 0xaf) || (r >= 0xb1 && r <= 0xb5) || r == 0xb8 || r == 0xb9)
			kx = 0.01607f, kz = 0.0207f;
		break;
	}
	*X = x * kx + ox, *Y = oy - z * kz;
	// the west apartment building shown on its own map (no east map yet)
	if (!F(25) && F(26) && (s_shown == 7 || s_shown == 8)) {
		if (r >= 0x20 && r <= 0x28 && r != 0x25 && r != 0x26)
			*X += s_shown == 7 ? 24.965286f : 164.96529f;
		else if (r == 0x25 || r == 0x26)
			*X += s_shown == 7 ? 16.965286f : 158.96529f;
	}
	if (r == 0xc0 && y <= -1900.0f) *X += 191.0f;
	else if (r == 0xcb && y <= -1200.0f) *X += 192.0f;
	else if (r == 0xcd && y >= -400.0f) *X -= 189.8f;
	return true;
}
