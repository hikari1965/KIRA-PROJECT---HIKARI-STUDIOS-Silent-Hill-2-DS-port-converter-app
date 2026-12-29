int bgm_room_id(int glb, float x, float z)
{
	if (!s_ok || glb < 0 || (u32)glb >= s_nglb)
		return 0;
	const GlbRooms* g = &s_glb[glb];
	int cell = (int)(x * 5e-5f + 16.0f) * 32 + (int)(z * 5e-5f + 16.0f);
	int block = (cell - (cell & 0x20)) - (cell & 1);
	for (u32 i = 0; i < g->n_exact; i++)
		if (g->cells[2 * i] == cell)
			return g->cells[2 * i + 1];
	for (u32 i = 0; i < g->n_block; i++)
		if (g->cells[2 * (g->n_exact + i)] == block)
			return g->cells[2 * (g->n_exact + i) + 1];
	return g->def;
}
static int pick_page(int stage, int room)
{
#define F(n) ev_flag(n)
	switch (stage) {
	case 2:
		return F(39) ? 0 : F(33) ? 0x2f : 0x2e;
	case 3:
	case 4:
		if (F(39) || F(618) || F(619))
			return 0;
		return F(36) ? 3 : 0x2f;
	case 5:
		return 3;
	case 6:
		if (!F(85) && room == 0x1e)
			return 7;
		return F(91) ? 9 : 4;
	case 7:
	case 8:
		return F(91) ? 9 : 5;
	case 9:
		return F(91) ? 9 : 6;
	case 10:
		if (!F(109) && room == 0x24)
			return 8;
		return 10;
	case 0xb:
	case 0x3a:
		return 10;
	case 0xc:
		return 0xc;
	case 0xe:
		if (F(619))
			return 0;
		return F(151) && !F(152) ? 0xd : 0xb;
	case 0xf:
		return 0xe;
	case 0x10:
	case 0x36:
		return 0xb;
	case 0x11:
	case 0x35:
		return 0xf;
	case 0x12:
	case 0x13:
	case 0x15:
		return 0x10;
	case 0x14:
		return 0x11;
	case 0x16:
		if (room == 0x34)
			return 0x12;
		if (room == 0x30)
			return 0x13;
		return 0x14;
	case 0x18:
	case 0x1a:
		return 0x14;
	case 0x17:
		return 0x17;
	case 0x19:
		return 0x15;
	case 0x1b:
		return 0x16;
	case 0x1d:
	case 0x1e:
		return 0x18;
	case 0x1f:
	case 0x20:
		return 0x19;
	case 0x21:
		return 0x1a;
	case 0x22:
		return 0x1b;
	case 0x23:
		return room == 0x8a && !F(335) ? 0x1c : 0x1b;
	case 0x24:
		return room == 0x89 || F(368) ? 0x1e : 0x1b;
	case 0x25:
		return 0x1f;
	case 0x26:
		return 0x20;
	case 0x27:
		return 0x23;
	case 0x28:
		return F(472) ? 0x22 : 0x23;
	case 0x29:
		return 0x24;
	case 0x2a:
		if (room != 0xa2)
			return 0x24;
		return F(527) ? 0x25 : 0;
	case 0x2b:
	case 0x2c:
		if (room == 0xac)
			return 0x27;
		return F(482) ? 0x2c : 0x26;
	case 0x2d:
	case 0x2e:
		return 0x28;
	case 0x2f:
		return 0x29;
	case 0x30:
	case 0x31:
	case 0x32:
	case 0x33:
		return 0x2a;
	case 0x37:
	case 0x38:
	case 0x39:
		return 0x2d;
	default:
		return 0;
	}
#undef F
}
