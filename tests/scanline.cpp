#include <minirender/Renderer.h>
#include <cmath>
#include <cstdio>

using namespace asl;
using namespace minirender;

static Vertex vertex(Vec2 p, float depth, bool perspective)
{
	float scale = perspective ? depth : 1.f;
	return Vertex(Vec3((p.x / 16 - 1) * scale, (1 - p.y / 16) * scale, -depth));
}

int main()
{
	Renderer renderer;
	renderer.setSaveNormals(false);
	renderer.setLighting(false);
	renderer.setSize(32, 32);

	for (int perspective = 0; perspective < 2; ++perspective)
	{
		renderer.setProjection(perspective ? projectionPerspective(-1, 1, -1, 1, 1, 10) : Matrix4::identity());
		for (int trial = 0; trial < 1000; ++trial)
		{
			Vec2 p[3];
			for (int k = 0; k < 3; ++k)
				p[k] = Vec2(asl::random(-16.f, 48.f), asl::random(-16.f, 48.f));
			if (trial % 3 == 0)
				p[1].y = p[0].y; // Flat top or bottom.
			float area = (p[1] - p[0]) ^ (p[2] - p[0]);
			if (fabs(area) < 0.01f)
				continue;
			if (area > 0)
				swap(p[1], p[2]);
			area = (p[1] - p[0]) ^ (p[2] - p[0]);
			Vertex v[3] = { vertex(p[0], 2, perspective), vertex(p[1], 4, perspective), vertex(p[2], 8, perspective) };
			renderer.clear();
			int offset = trial % 3;
			renderer.paintTriangle(v[offset], v[(offset + 1) % 3], v[(offset + 2) % 3], false);
			auto depth = renderer.getDepth();
			for (int y = 0; y < 32; ++y)
				for (int x = 0; x < 32; ++x)
				{
					Vec2  q(x + 0.5f, y + 0.5f);
					float b = ((q - p[0]) ^ (p[2] - p[0])) / area;
					float c = ((p[1] - p[0]) ^ (q - p[0])) / area;
					float a = 1 - b - c;
					// Exact-edge ownership is checked separately below.
					if (fabs(a) < 1e-4f || fabs(b) < 1e-4f || fabs(c) < 1e-4f)
						continue;
					bool  inside = a > 0 && b > 0 && c > 0;
					float expected = perspective ? 1 / (a / 2 + b / 4 + c / 8) : -2 * a - 4 * b - 8 * c;
					if ((depth(y, x) < 1e10f) != inside || (inside && fabs(depth(y, x) - expected) > 0.002f))
					{
						std::fprintf(stderr, "Mismatch: projection %d trial %d pixel %d,%d\n", perspective, trial, x, y);
						return 1;
					}
				}
		}
	}
	renderer.setProjection(Matrix4::identity());
	Vec2 corners[] = { Vec2(4.5f, 4.5f), Vec2(4.5f, 28.5f), Vec2(28.5f, 28.5f), Vec2(28.5f, 4.5f) };
	int  coverage[32][32] = {};
	for (int t = 0; t < 2; ++t)
	{
		renderer.clear();
		renderer.paintTriangle(vertex(corners[0], 2, false), vertex(corners[t + 1], 2, false),
		                       vertex(corners[t + 2], 2, false), false);
		auto depth = renderer.getDepth();
		for (int y = 0; y < 32; ++y)
			for (int x = 0; x < 32; ++x)
				coverage[y][x] += depth(y, x) < 1e10f;
	}
	for (int y = 0; y < 32; ++y)
		for (int x = 0; x < 32; ++x)
			if (coverage[y][x] != int(x > 4 && x <= 28 && y > 4 && y <= 28))
				return 2;
	std::puts("Scanline coverage and depth checks passed.");
}
