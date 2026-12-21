using System;

namespace HimiiEngine
{
    /// <summary>在字段上方显示分组标题。</summary>
    [AttributeUsage(AttributeTargets.Field)]
    public sealed class HeaderAttribute : Attribute
    {
        /// <summary>显示文本。</summary>
        public string Text { get; }
        /// <summary>指定字段组标题。</summary>
        public HeaderAttribute(string text) => Text = text;
    }

    /// <summary>使用闭区间滑块编辑整数或单精度浮点数。</summary>
    [AttributeUsage(AttributeTargets.Field)]
    public sealed class RangeAttribute : Attribute
    {
        /// <summary>允许的最小值。</summary>
        public float Minimum { get; }
        /// <summary>允许的最大值。</summary>
        public float Maximum { get; }
        /// <summary>指定滑块的下界和上界。</summary>
        public RangeAttribute(float minimum, float maximum) => (Minimum, Maximum) = (minimum, maximum);
    }

    /// <summary>指针悬停在属性行时显示说明。</summary>
    [AttributeUsage(AttributeTargets.Field)]
    public sealed class TooltipAttribute : Attribute
    {
        /// <summary>显示文本。</summary>
        public string Text { get; }
        /// <summary>指定悬停说明。</summary>
        public TooltipAttribute(string text) => Text = text;
    }

    /// <summary>在字段上方留出指定高度的间距。</summary>
    [AttributeUsage(AttributeTargets.Field)]
    public sealed class SpaceAttribute : Attribute
    {
        /// <summary>留白高度。</summary>
        public float Height { get; }
        /// <summary>指定字段前的间距。</summary>
        public SpaceAttribute(float height = 8) => Height = height;
    }

    /// <summary>保留字段的序列化行为，在属性面板中隐藏该字段。</summary>
    [AttributeUsage(AttributeTargets.Field)]
    public sealed class HideInInspectorAttribute : Attribute { }

    /// <summary>仅禁止通过属性面板修改字段。</summary>
    [AttributeUsage(AttributeTargets.Field)]
    public sealed class ReadOnlyAttribute : Attribute { }

    /// <summary>限制属性面板中整数或单精度浮点数的最小输入值。</summary>
    [AttributeUsage(AttributeTargets.Field)]
    public sealed class MinAttribute : Attribute
    {
        /// <summary>允许的最小值。</summary>
        public float Minimum { get; }
        /// <summary>指定输入下界。</summary>
        public MinAttribute(float minimum) => Minimum = minimum;
    }

    /// <summary>按指定行数显示多行字符串输入框。</summary>
    [AttributeUsage(AttributeTargets.Field)]
    public sealed class MultilineAttribute : Attribute
    {
        /// <summary>输入框的可见行数。</summary>
        public int Lines { get; }
        /// <summary>指定字符串输入框的行数。</summary>
        public MultilineAttribute(int lines = 3) => Lines = lines;
    }
}
