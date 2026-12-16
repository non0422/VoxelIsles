// Session-local style: never replace the editor's global brushes.
struct FIslandStyle
{
	static FLinearColor Accent(int Page)
	{
		static const FLinearColor Colors[]={
			{.94f,.73f,.29f},{.51f,.78f,.24f},{.16f,.72f,.96f},{.21f,.79f,.43f},
			{.68f,.72f,.79f},{.98f,.45f,.59f},{1.f,.34f,.18f}};
		return Colors[FMath::Clamp(Page+1,0,Num+1)];
	}
	static const FSlateBrush* Tile() { return FAppStyle::GetBrush("WhiteBrush"); }
	static const FButtonStyle* Button()
	{
		static const FButtonStyle Style=FButtonStyle(FAppStyle::Get().GetWidgetStyle<FButtonStyle>("Button"))
			.SetNormal(FSlateColorBrush(FLinearColor(.76f,.76f,.76f)))
			.SetHovered(FSlateColorBrush(FLinearColor::White))
			.SetPressed(FSlateColorBrush(FLinearColor(.48f,.48f,.48f)))
			.SetNormalPadding(FMargin(3)).SetPressedPadding(FMargin(3,5,3,1));
		return &Style;
	}
};

class SIslandGlyph final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SIslandGlyph) {} SLATE_ARGUMENT(int, Page) SLATE_END_ARGS()
	void Construct(const FArguments& Args) { Index=Args._Page+1; }
	FVector2D ComputeDesiredSize(float) const override { return FVector2D(21,21); }
	int32 OnPaint(const FPaintArgs&,const FGeometry& G,const FSlateRect&,FSlateWindowElementList& Out,
		int32 Layer,const FWidgetStyle&,bool) const override
	{
		static constexpr uint8 Rows[][7]={
			{119,119,119,0,119,119,119},{0,127,127,90,127,127,127},{0,0,34,85,8,34,85},
			{8,28,62,28,127,8,8},{0,28,62,119,127,127,0},{8,28,8,73,42,28,8},{0,1,9,9,41,41,127}};
		for(int Y=0;Y<7;++Y)
		for(int X=0;X<7;++X)
		{
			if(!(Rows[Index][Y]&(64>>X))) continue;
			auto Ink=FIslandStyle::Accent(Index-1);
			if(Index==1 && Y>2) Ink=FLinearColor(.57f,.32f,.15f);
			if(Y>3 && (X+Y)%3==1) Ink*=.74f;
			FSlateDrawElement::MakeBox(Out,Layer,G.ToPaintGeometry(FVector2f(3,3),
				FSlateLayoutTransform(FVector2f(X*3,Y*3))),FIslandStyle::Tile(),ESlateDrawEffect::None,Ink);
		}
		return Layer;
	}
private:
	int Index=0;
};
